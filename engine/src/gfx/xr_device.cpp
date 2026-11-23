/*
 * xr_device.cpp
 *
 * Vega Strike - Space Simulation, Combat and Trading
 * Copyright (C) 2001-2026 The Vega Strike Contributors:
 * Project creator: Daniel Horn
 * Original development team: As listed in the AUTHORS file
 * Current development team: Roy Falk, Benjamen R. Meyer, Stephen G. Tuggy
 *
 *
 * https://github.com/vegastrike/Vega-Strike-Engine-Source
 *
 * This file is part of Vega Strike.
 *
 * Vega Strike is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 *
 * Vega Strike is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Vega Strike.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "gfx/xr_device.h"

#include "configuration/configuration.h"

#if !defined(VS_ENABLE_OPENXR)

namespace XrDevice {
bool WantsVR() { return false; }
bool Active() { return false; }
bool BeginFrame() { return false; }
int EyeCount() { return 0; }
void BeginEye(int) {}
void EndEye(int) {}
void EndFrame() {}
void DrawOnPanel(void (*)(int, int)) {}
void ShowWindowOnPanel(int, int, int, int) {}
void Recenter() {}
void Shutdown() {}
} // namespace XrDevice

#else // VS_ENABLE_OPENXR

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include <boost/format.hpp>

#include "gldrv/gl_globals.h"
#include "gldrv/gl_render_target.h"
#include "gfx/stereo_camera.h"
#include "src/gfxlib.h"
#include "src/vs_logging.h"

// The Xlib/GLX headers define macros (None, Bool, Status, ...) that clash
// with engine names, so they come after every engine header
#include <X11/Xlib.h>
#include <GL/glx.h>

#define XR_USE_PLATFORM_XLIB
#define XR_USE_GRAPHICS_API_OPENGL
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

#ifndef GL_SRGB8_ALPHA8
#define GL_SRGB8_ALPHA8 0x8C43
#endif

namespace {

constexpr int kEyes = 2;

struct Eye {
    XrSwapchain swapchain = XR_NULL_HANDLE;
    int width = 0;
    int height = 0;
    std::vector<vsgl::RenderTarget> targets;   // one per swapchain image
    uint32_t image = 0;
    StereoCamera camera;
};

struct State {
    bool tried = false;             // started (or failed to start) already
    bool failed = false;
    XrInstance instance = XR_NULL_HANDLE;
    XrSystemId system = XR_NULL_SYSTEM_ID;
    XrSession session = XR_NULL_HANDLE;
    XrSpace local_space = XR_NULL_HANDLE;
    XrSpace view_space = XR_NULL_HANDLE;
    XrSessionState session_state = XR_SESSION_STATE_UNKNOWN;
    bool running = false;
    std::array<Eye, kEyes> eyes;
    std::array<XrView, kEyes> views{};
    GLenum color_format = GL_RGBA8;

    // Frame in progress
    bool frame_begun = false;
    bool frame_drawn = false;
    XrFrameState frame_state{XR_TYPE_FRAME_STATE};

    // The head pose treated as the centre of the cockpit view (yaw and position)
    bool recenter_pending = true;
    XrQuaternionf center_yaw{0, 0, 0, 1};
    XrVector3f center_position{0, 0, 0};

    // Frames the headset did not want drawn (not worn, or not tracking), for the log
    int frames_not_drawn = 0;

    // The flat cockpit and HUD: drawn once per frame into this panel, which the
    // headset shows fixed in the cockpit in front of the centred head
    XrSwapchain hud_swapchain = XR_NULL_HANDLE;
    int hud_width = 0;
    int hud_height = 0;
    std::vector<vsgl::RenderTarget> hud_targets;
    uint32_t hud_image = 0;
    bool hud_drawn = false;
    vsgl::RenderTarget *hud_return_target = nullptr;
    // The shape the panel shows its image at: 0 = the monitor's aspect (the
    // cockpit); a base screen uses its own letterboxed shape
    float hud_aspect = 0.0F;
    bool hud_acquired = false;  // this frame's panel image is ours until released
    bool eyes_drawn = false;    // the eye images were drawn this frame
};

State g;

bool Check(XrResult result, const char *what) {
    if (XR_SUCCEEDED(result)) {
        return true;
    }
    char text[XR_MAX_RESULT_STRING_SIZE] = "";
    if (g.instance != XR_NULL_HANDLE) {
        xrResultToString(g.instance, result, text);
    }
    VS_LOG(error, (boost::format("OpenXR: %1% failed: %2% (%3%)") % what % text % static_cast<int>(result)));
    return false;
}

// --- quaternion helpers (x, y, z, w) ---

XrQuaternionf Multiply(const XrQuaternionf &a, const XrQuaternionf &b) {
    return XrQuaternionf{
            a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
            a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
            a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}

XrQuaternionf Conjugate(const XrQuaternionf &q) {
    return XrQuaternionf{-q.x, -q.y, -q.z, q.w};
}

XrVector3f Rotate(const XrQuaternionf &q, const XrVector3f &v) {
    const XrQuaternionf p{v.x, v.y, v.z, 0};
    const XrQuaternionf r = Multiply(Multiply(q, p), Conjugate(q));
    return XrVector3f{r.x, r.y, r.z};
}

/// Only the turn about the vertical axis of `q`, so recentring never tilts the horizon
XrQuaternionf YawOf(const XrQuaternionf &q) {
    const XrVector3f forward = Rotate(q, XrVector3f{0, 0, -1});
    const float yaw = std::atan2(-forward.x, -forward.z);
    return XrQuaternionf{0, std::sin(yaw / 2), 0, std::cos(yaw / 2)};
}

float WorldScale() {
    const auto &graphics = configuration().graphics;
    if (graphics.vr.world_scale_flt > 0.0F) {
        return graphics.vr.world_scale_flt;
    }
    const float display_scale = graphics.hud.distance_display_scale_flt;
    return display_scale > 0.0F ? 1.0F / display_scale : 1.0F;
}

void Fail(const std::string &why) {
    VS_LOG(error, (boost::format("VR is turned on but could not start: %1%. Drawing to the monitor instead.") % why));
    g.failed = true;
    XrDevice::Shutdown();
}

bool CreateInstance() {
    uint32_t count = 0;
    xrEnumerateInstanceExtensionProperties(nullptr, 0, &count, nullptr);
    std::vector<XrExtensionProperties> extensions(count, {XR_TYPE_EXTENSION_PROPERTIES});
    xrEnumerateInstanceExtensionProperties(nullptr, count, &count, extensions.data());
    const bool has_gl = std::any_of(extensions.begin(), extensions.end(), [](const XrExtensionProperties &e) {
        return std::strcmp(e.extensionName, XR_KHR_OPENGL_ENABLE_EXTENSION_NAME) == 0;
    });
    if (!has_gl) {
        Fail("the OpenXR runtime does not support OpenGL (" XR_KHR_OPENGL_ENABLE_EXTENSION_NAME ")");
        return false;
    }
    const char *enabled[] = {XR_KHR_OPENGL_ENABLE_EXTENSION_NAME};
    XrInstanceCreateInfo info{XR_TYPE_INSTANCE_CREATE_INFO};
    std::strncpy(info.applicationInfo.applicationName, "Vega Strike", XR_MAX_APPLICATION_NAME_SIZE - 1);
    std::strncpy(info.applicationInfo.engineName, "Vega Strike", XR_MAX_ENGINE_NAME_SIZE - 1);
    info.applicationInfo.applicationVersion = 1;
    info.applicationInfo.engineVersion = 1;
    info.applicationInfo.apiVersion = XR_API_VERSION_1_0;
    info.enabledExtensionCount = 1;
    info.enabledExtensionNames = enabled;
    if (!Check(xrCreateInstance(&info, &g.instance), "xrCreateInstance")) {
        Fail("no OpenXR runtime (is SteamVR or Monado running?)");
        return false;
    }
    XrInstanceProperties properties{XR_TYPE_INSTANCE_PROPERTIES};
    if (XR_SUCCEEDED(xrGetInstanceProperties(g.instance, &properties))) {
        VS_LOG(important_info, (boost::format("OpenXR runtime: %1% %2%.%3%.%4%") % properties.runtimeName
                % XR_VERSION_MAJOR(properties.runtimeVersion) % XR_VERSION_MINOR(properties.runtimeVersion)
                % XR_VERSION_PATCH(properties.runtimeVersion)));
    }
    XrSystemGetInfo system_info{XR_TYPE_SYSTEM_GET_INFO};
    system_info.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    if (!Check(xrGetSystem(g.instance, &system_info, &g.system), "xrGetSystem")) {
        Fail("no headset found (is it connected and switched on?)");
        return false;
    }
    return true;
}

bool CreateSession() {
    PFN_xrGetOpenGLGraphicsRequirementsKHR get_requirements = nullptr;
    xrGetInstanceProcAddr(g.instance, "xrGetOpenGLGraphicsRequirementsKHR",
            reinterpret_cast<PFN_xrVoidFunction *>(&get_requirements));
    XrGraphicsRequirementsOpenGLKHR requirements{XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_KHR};
    if (!get_requirements
            || !Check(get_requirements(g.instance, g.system, &requirements), "xrGetOpenGLGraphicsRequirementsKHR")) {
        Fail("could not read the runtime's OpenGL requirements");
        return false;
    }

    // The runtime shares the game's GLX context; Wayland/EGL contexts have no
    // binding SteamVR understands, so the window must be an X11 one
    Display *display = glXGetCurrentDisplay();
    GLXContext context = glXGetCurrentContext();
    GLXDrawable drawable = glXGetCurrentDrawable();
    if (!display || !context) {
        Fail("the game window has no GLX context (VR needs SDL's X11 video driver)");
        return false;
    }
    XrGraphicsBindingOpenGLXlibKHR binding{XR_TYPE_GRAPHICS_BINDING_OPENGL_XLIB_KHR};
    binding.xDisplay = display;
    binding.glxContext = context;
    binding.glxDrawable = drawable;
    int fbconfig_id = 0;
    glXQueryContext(display, context, GLX_FBCONFIG_ID, &fbconfig_id);
    const int attributes[] = {GLX_FBCONFIG_ID, fbconfig_id, 0};
    int configs = 0;
    GLXFBConfig *config = glXChooseFBConfig(display, DefaultScreen(display), attributes, &configs);
    if (config && configs > 0) {
        binding.glxFBConfig = config[0];
        XVisualInfo *visual = glXGetVisualFromFBConfig(display, config[0]);
        if (visual) {
            binding.visualid = static_cast<uint32_t>(visual->visualid);
            XFree(visual);
        }
    }
    if (config) {
        XFree(config);
    }

    XrSessionCreateInfo info{XR_TYPE_SESSION_CREATE_INFO};
    info.next = &binding;
    info.systemId = g.system;
    if (!Check(xrCreateSession(g.instance, &info, &g.session), "xrCreateSession")) {
        Fail("could not start a headset session");
        return false;
    }

    XrReferenceSpaceCreateInfo space{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    space.poseInReferenceSpace.orientation.w = 1.0F;
    space.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
    if (!Check(xrCreateReferenceSpace(g.session, &space, &g.local_space), "xrCreateReferenceSpace(LOCAL)")) {
        Fail("no seated reference space");
        return false;
    }
    space.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
    Check(xrCreateReferenceSpace(g.session, &space, &g.view_space), "xrCreateReferenceSpace(VIEW)");
    return true;
}

bool CreateSwapchains() {
    uint32_t count = 0;
    xrEnumerateViewConfigurationViews(g.instance, g.system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 0, &count,
            nullptr);
    std::vector<XrViewConfigurationView> views(count, {XR_TYPE_VIEW_CONFIGURATION_VIEW});
    xrEnumerateViewConfigurationViews(g.instance, g.system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, count, &count,
            views.data());
    if (count != kEyes) {
        Fail("the headset does not offer a two-eye view");
        return false;
    }

    // Match the window's colour encoding, so the image looks the same in the headset
    uint32_t format_count = 0;
    xrEnumerateSwapchainFormats(g.session, 0, &format_count, nullptr);
    std::vector<int64_t> formats(format_count);
    xrEnumerateSwapchainFormats(g.session, format_count, &format_count, formats.data());
    const GLenum wanted = vsgl::WindowColorFormat();
    const GLenum other = wanted == GL_SRGB8_ALPHA8 ? GL_RGBA8 : GL_SRGB8_ALPHA8;
    if (std::find(formats.begin(), formats.end(), wanted) != formats.end()) {
        g.color_format = wanted;
    } else if (std::find(formats.begin(), formats.end(), other) != formats.end()) {
        g.color_format = other;
    } else {
        Fail("the runtime offers no RGBA8 swapchain format");
        return false;
    }

    const float scale = std::max(0.25F, std::min(configuration().graphics.vr.resolution_scale_flt, 2.0F));
    const int max_size = vsgl::MaxRenderTargetSize();
    for (int i = 0; i < kEyes; ++i) {
        Eye &eye = g.eyes[i];
        eye.width = std::min<int>(max_size, std::lround(views[i].recommendedImageRectWidth * scale));
        eye.height = std::min<int>(max_size, std::lround(views[i].recommendedImageRectHeight * scale));
        eye.width = std::min<int>(eye.width, views[i].maxImageRectWidth);
        eye.height = std::min<int>(eye.height, views[i].maxImageRectHeight);

        XrSwapchainCreateInfo info{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        info.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_TRANSFER_SRC_BIT;
        info.format = g.color_format;
        info.sampleCount = 1;
        info.width = eye.width;
        info.height = eye.height;
        info.faceCount = 1;
        info.arraySize = 1;
        info.mipCount = 1;
        if (!Check(xrCreateSwapchain(g.session, &info, &eye.swapchain), "xrCreateSwapchain")) {
            Fail("could not create the eye images");
            return false;
        }
        uint32_t images = 0;
        xrEnumerateSwapchainImages(eye.swapchain, 0, &images, nullptr);
        std::vector<XrSwapchainImageOpenGLKHR> textures(images, {XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_KHR});
        xrEnumerateSwapchainImages(eye.swapchain, images, &images,
                reinterpret_cast<XrSwapchainImageBaseHeader *>(textures.data()));
        eye.targets.clear();
        eye.targets.resize(images);
        for (uint32_t t = 0; t < images; ++t) {
            vsgl::RenderTargetDesc desc;
            desc.width = eye.width;
            desc.height = eye.height;
            desc.color_format = g.color_format;
            desc.depth_stencil = true;
            if (!eye.targets[t].CreateForTexture(textures[t].image, GL_TEXTURE_2D, 0, desc)) {
                Fail("could not draw into the eye images");
                return false;
            }
        }
        VS_LOG(important_info, (boost::format("OpenXR: eye %1% renders at %2%x%3% (%4% images)")
                % i % eye.width % eye.height % images));
    }
    return true;
}

/// Takes this frame's cockpit panel image (once), cleared fully transparent so
/// the scene shows through wherever nothing is drawn. It stays ours until
/// ReleaseHudPanel, so the cockpit (during the first eye) and ImGui (at the end
/// of the frame) can both draw into it.
bool AcquireHudPanel() {
    if (g.hud_acquired) {
        return true;
    }
    XrSwapchainImageAcquireInfo acquire{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
    if (!Check(xrAcquireSwapchainImage(g.hud_swapchain, &acquire, &g.hud_image), "xrAcquireSwapchainImage(cockpit)")) {
        return false;
    }
    XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
    wait.timeout = XR_INFINITE_DURATION;
    Check(xrWaitSwapchainImage(g.hud_swapchain, &wait), "xrWaitSwapchainImage(cockpit)");
    g.hud_acquired = true;
    vsgl::RenderTarget *previous = vsgl::CurrentRenderTarget();
    vsgl::BindRenderTarget(&g.hud_targets[g.hud_image]);
    GLfloat clear[4];
    glGetFloatv(GL_COLOR_CLEAR_VALUE, clear);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    glClearColor(clear[0], clear[1], clear[2], clear[3]);
    vsgl::BindRenderTarget(previous);
    g.hud_drawn = true;
    g.hud_aspect = 0.0F;
    return true;
}

void ReleaseHudPanel() {
    if (!g.hud_acquired) {
        return;
    }
    g.hud_acquired = false;
    g.hud_targets[g.hud_image].Resolve();
    XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    Check(xrReleaseSwapchainImage(g.hud_swapchain, &release), "xrReleaseSwapchainImage(cockpit)");
}

void HudPanelBegin() {
    if (!AcquireHudPanel()) {
        return;
    }
    g.hud_return_target = vsgl::CurrentRenderTarget();
    vsgl::BindRenderTarget(&g.hud_targets[g.hud_image]);
}

void HudPanelEnd() {
    if (!g.hud_acquired) {
        return;
    }
    vsgl::BindRenderTarget(g.hud_return_target);
}

bool CreateHudPanel() {
    // The panel has the monitor's resolution and shape, so the 2D layout is unchanged
    const auto &graphics = configuration().graphics;
    g.hud_width = std::max(64, std::min(graphics.resolution_x, vsgl::MaxRenderTargetSize()));
    g.hud_height = std::max(64, std::min(graphics.resolution_y, vsgl::MaxRenderTargetSize()));
    XrSwapchainCreateInfo info{XR_TYPE_SWAPCHAIN_CREATE_INFO};
    info.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
    info.format = g.color_format;
    info.sampleCount = 1;
    info.width = g.hud_width;
    info.height = g.hud_height;
    info.faceCount = 1;
    info.arraySize = 1;
    info.mipCount = 1;
    if (!Check(xrCreateSwapchain(g.session, &info, &g.hud_swapchain), "xrCreateSwapchain(cockpit)")) {
        Fail("could not create the cockpit panel");
        return false;
    }
    uint32_t images = 0;
    xrEnumerateSwapchainImages(g.hud_swapchain, 0, &images, nullptr);
    std::vector<XrSwapchainImageOpenGLKHR> textures(images, {XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_KHR});
    xrEnumerateSwapchainImages(g.hud_swapchain, images, &images,
            reinterpret_cast<XrSwapchainImageBaseHeader *>(textures.data()));
    g.hud_targets.clear();
    g.hud_targets.resize(images);
    for (uint32_t t = 0; t < images; ++t) {
        vsgl::RenderTargetDesc desc;
        desc.width = g.hud_width;
        desc.height = g.hud_height;
        desc.color_format = g.color_format;
        desc.depth_stencil = true;     // VDUs draw 3D target views
        if (!g.hud_targets[t].CreateForTexture(textures[t].image, GL_TEXTURE_2D, 0, desc)) {
            Fail("could not draw into the cockpit panel");
            return false;
        }
    }
    StereoCamera::SetHudPanelHandler(&HudPanelBegin, &HudPanelEnd);
    VS_LOG(important_info, (boost::format("OpenXR: cockpit panel %1%x%2%, %3% m in front of the eyes")
            % g.hud_width % g.hud_height % configuration().graphics.vr.cockpit_distance_flt));
    return true;
}

/// Where the cockpit panel hangs: straight ahead of the centred head, square to
/// it, as wide and tall as the monitor's field of view at that distance
XrCompositionLayerQuad HudPanelLayer() {
    const auto &graphics = configuration().graphics;
    const float distance = std::max(0.1F, graphics.vr.cockpit_distance_flt);
    const float half_height = distance * std::tan(graphics.fov_flt * static_cast<float>(M_PI) / 360.0F);
    float aspect = g.hud_aspect;
    if (aspect <= 0.0F) {
        aspect = graphics.aspect_flt > 0.0F ? graphics.aspect_flt
                : static_cast<float>(g.hud_width) / static_cast<float>(g.hud_height);
    }
    const XrVector3f ahead = Rotate(g.center_yaw, XrVector3f{0, 0, -distance});

    XrCompositionLayerQuad quad{XR_TYPE_COMPOSITION_LAYER_QUAD};
    // The panel is drawn as premultiplied alpha: additive HUD glows add, sprites cover
    quad.layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
    quad.space = g.local_space;
    quad.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
    quad.subImage.swapchain = g.hud_swapchain;
    quad.subImage.imageRect.offset = {0, 0};
    quad.subImage.imageRect.extent = {g.hud_width, g.hud_height};
    quad.pose.orientation = g.center_yaw;
    quad.pose.position = XrVector3f{g.center_position.x + ahead.x, g.center_position.y + ahead.y,
            g.center_position.z + ahead.z};
    quad.size = XrExtent2Df{2.0F * half_height * aspect, 2.0F * half_height};
    return quad;
}

void Start() {
    g.tried = true;
    if (!CreateInstance() || !CreateSession() || !CreateSwapchains() || !CreateHudPanel()) {
        return;
    }
    VS_LOG(important_info, "OpenXR: headset ready; waiting for the session to start");
}

void PollEvents() {
    XrEventDataBuffer event{XR_TYPE_EVENT_DATA_BUFFER};
    while (xrPollEvent(g.instance, &event) == XR_SUCCESS) {
        switch (event.type) {
            case XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED: {
                const auto &changed = reinterpret_cast<const XrEventDataSessionStateChanged &>(event);
                g.session_state = changed.state;
                static const char *const kStateNames[] = {"unknown", "idle", "ready", "synchronized", "visible",
                        "focused", "stopping", "loss pending", "exiting"};
                if (changed.state >= XR_SESSION_STATE_UNKNOWN && changed.state <= XR_SESSION_STATE_EXITING) {
                    VS_LOG(important_info, (boost::format("OpenXR: session %1%") % kStateNames[changed.state]));
                }
                if (changed.state == XR_SESSION_STATE_READY) {
                    XrSessionBeginInfo begin{XR_TYPE_SESSION_BEGIN_INFO};
                    begin.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
                    g.running = Check(xrBeginSession(g.session, &begin), "xrBeginSession");
                    g.recenter_pending = true;
                    if (g.running) {
                        VS_LOG(important_info, "OpenXR: session running");
                    }
                } else if (changed.state == XR_SESSION_STATE_STOPPING) {
                    xrEndSession(g.session);
                    g.running = false;
                    VS_LOG(important_info, "OpenXR: session stopped");
                } else if (changed.state == XR_SESSION_STATE_EXITING
                        || changed.state == XR_SESSION_STATE_LOSS_PENDING) {
                    g.running = false;
                    Fail("the runtime ended the session");
                    return;
                }
                break;
            }
            case XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING:
                g.running = false;
                Fail("the OpenXR runtime is shutting down");
                return;
            case XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING:
                g.recenter_pending = true;
                break;
            default:
                break;
        }
        event = {XR_TYPE_EVENT_DATA_BUFFER};
    }
}

void UpdateCenter(XrTime time) {
    if (!g.recenter_pending || g.view_space == XR_NULL_HANDLE) {
        return;
    }
    XrSpaceLocation head{XR_TYPE_SPACE_LOCATION};
    if (XR_FAILED(xrLocateSpace(g.view_space, g.local_space, time, &head))) {
        return;
    }
    const XrSpaceLocationFlags needed = XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_POSITION_VALID_BIT;
    if ((head.locationFlags & needed) != needed) {
        return;
    }
    g.center_yaw = YawOf(head.pose.orientation);
    g.center_position = head.pose.position;
    g.recenter_pending = false;
}

bool LocateEyes(XrTime time) {
    XrViewLocateInfo info{XR_TYPE_VIEW_LOCATE_INFO};
    info.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    info.displayTime = time;
    info.space = g.local_space;
    XrViewState state{XR_TYPE_VIEW_STATE};
    uint32_t count = 0;
    for (auto &view : g.views) {
        view = {XR_TYPE_VIEW};
    }
    if (XR_FAILED(xrLocateViews(g.session, &info, &state, kEyes, &count, g.views.data())) || count != kEyes) {
        return false;
    }
    if ((state.viewStateFlags & XR_VIEW_STATE_ORIENTATION_VALID_BIT) == 0) {
        return false;
    }
    UpdateCenter(time);

    // Eye poses relative to the centre: the cockpit camera looks where the
    // centred head looks; turning the head turns the eye cameras from there
    const XrQuaternionf to_center = Conjugate(g.center_yaw);
    const float world_scale = WorldScale();
    for (int i = 0; i < kEyes; ++i) {
        const XrPosef &pose = g.views[i].pose;
        const XrQuaternionf orientation = Multiply(to_center, pose.orientation);
        const XrVector3f offset{pose.position.x - g.center_position.x, pose.position.y - g.center_position.y,
                pose.position.z - g.center_position.z};
        const XrVector3f position = Rotate(to_center, offset);
        StereoCamera &camera = g.eyes[i].camera;
        camera.orientation[0] = orientation.x;
        camera.orientation[1] = orientation.y;
        camera.orientation[2] = orientation.z;
        camera.orientation[3] = orientation.w;
        camera.position[0] = position.x;
        camera.position[1] = position.y;
        camera.position[2] = position.z;
        camera.angle_left = g.views[i].fov.angleLeft;
        camera.angle_right = g.views[i].fov.angleRight;
        camera.angle_down = g.views[i].fov.angleDown;
        camera.angle_up = g.views[i].fov.angleUp;
        camera.world_scale = world_scale;
    }
    return true;
}

} // namespace

namespace XrDevice {

bool WantsVR() {
    return configuration().graphics.vr.enabled;
}

bool Active() {
    return g.session != XR_NULL_HANDLE && !g.failed;
}

bool BeginFrame() {
    g.frame_begun = false;
    g.frame_drawn = false;
    g.hud_drawn = false;
    g.eyes_drawn = false;
    if (!WantsVR() || g.failed) {
        return false;
    }
    if (!g.tried) {
        Start();
        if (g.failed) {
            return false;
        }
    }
    PollEvents();
    if (!g.running || g.failed) {
        return false;
    }
    g.frame_state = {XR_TYPE_FRAME_STATE};
    XrFrameWaitInfo wait{XR_TYPE_FRAME_WAIT_INFO};
    if (!Check(xrWaitFrame(g.session, &wait, &g.frame_state), "xrWaitFrame")) {
        return false;
    }
    XrFrameBeginInfo begin{XR_TYPE_FRAME_BEGIN_INFO};
    if (!Check(xrBeginFrame(g.session, &begin), "xrBeginFrame")) {
        return false;
    }
    g.frame_begun = true;
    g.frame_drawn = g.frame_state.shouldRender && LocateEyes(g.frame_state.predictedDisplayTime);
    if (!g.frame_drawn) {
        ++g.frames_not_drawn;
    }
    return g.frame_drawn;
}

int EyeCount() {
    return kEyes;
}

void BeginEye(int index) {
    Eye &eye = g.eyes[index];
    XrSwapchainImageAcquireInfo acquire{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
    Check(xrAcquireSwapchainImage(eye.swapchain, &acquire, &eye.image), "xrAcquireSwapchainImage");
    XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
    wait.timeout = XR_INFINITE_DURATION;
    Check(xrWaitSwapchainImage(eye.swapchain, &wait), "xrWaitSwapchainImage");

    vsgl::BindRenderTarget(&eye.targets[eye.image]);
    GFXClear(GFXTRUE, GFXTRUE, GFXTRUE);
    eye.camera.Begin(index > 0);
    g.eyes_drawn = true;
}

void EndEye(int index) {
    Eye &eye = g.eyes[index];
    StereoCamera::End();
    vsgl::RenderTarget &target = eye.targets[eye.image];
    if (index == 0 && configuration().graphics.vr.mirror) {
        vsgl::BlitToWindow(target);         // leaves the window bound
    } else {
        target.Resolve();
        vsgl::BindRenderTarget(nullptr);
    }
    XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    Check(xrReleaseSwapchainImage(eye.swapchain, &release), "xrReleaseSwapchainImage");
}

void EndFrame() {
    if (!g.frame_begun) {
        return;
    }
    g.frame_begun = false;
    ReleaseHudPanel();
    std::array<XrCompositionLayerProjectionView, kEyes> layer_views{};
    XrCompositionLayerProjection layer{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
    XrCompositionLayerQuad cockpit{XR_TYPE_COMPOSITION_LAYER_QUAD};
    // The scene (when the eyes were drawn) first, then the panel over it
    const XrCompositionLayerBaseHeader *layers[2] = {};
    XrFrameEndInfo end{XR_TYPE_FRAME_END_INFO};
    end.displayTime = g.frame_state.predictedDisplayTime;
    end.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    if (g.frame_drawn && g.eyes_drawn) {
        for (int i = 0; i < kEyes; ++i) {
            layer_views[i] = {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW};
            // The eyes were drawn from these exact poses, so the runtime can
            // correct for head movement since (reprojection)
            layer_views[i].pose = g.views[i].pose;
            layer_views[i].fov = g.views[i].fov;
            layer_views[i].subImage.swapchain = g.eyes[i].swapchain;
            layer_views[i].subImage.imageRect.offset = {0, 0};
            layer_views[i].subImage.imageRect.extent = {g.eyes[i].width, g.eyes[i].height};
        }
        layer.space = g.local_space;
        layer.viewCount = kEyes;
        layer.views = layer_views.data();
        layers[end.layerCount++] = reinterpret_cast<XrCompositionLayerBaseHeader *>(&layer);
    }
    if (g.frame_drawn && g.hud_drawn) {
        cockpit = HudPanelLayer();
        layers[end.layerCount++] = reinterpret_cast<XrCompositionLayerBaseHeader *>(&cockpit);
    }
    end.layers = end.layerCount ? layers : nullptr;
    if (Check(xrEndFrame(g.session, &end), "xrEndFrame") && g.frame_drawn) {
        // Report the headset frame rate now and then (and the first frame), for tuning
        static int frames = 0;
        static XrTime since = 0;
        const XrTime now = g.frame_state.predictedDisplayTime;
        if (since == 0) {
            VS_LOG(important_info, "OpenXR: first frame shown in the headset");
            since = now;
        } else if (++frames, now - since >= 30'000'000'000LL) {
            VS_LOG(important_info, (boost::format("OpenXR: %1$.1f frames per second in the headset"
                    " (%2% frames not drawn: headset idle or not tracking)")
                    % (frames * 1e9 / static_cast<double>(now - since)) % g.frames_not_drawn));
            g.frames_not_drawn = 0;
            frames = 0;
            since = now;
        }
    }
    g.frame_drawn = false;
}

void DrawOnPanel(void (*draw)(int width, int height)) {
    if (!g.frame_drawn || !g.eyes_drawn || g.hud_swapchain == XR_NULL_HANDLE || !AcquireHudPanel()) {
        return;
    }
    vsgl::RenderTarget *previous = vsgl::CurrentRenderTarget();
    vsgl::BindRenderTarget(&g.hud_targets[g.hud_image]);
    draw(g.hud_width, g.hud_height);
    vsgl::BindRenderTarget(previous);
}

void ShowWindowOnPanel(int x, int y, int width, int height) {
    if (!g.frame_drawn || g.hud_swapchain == XR_NULL_HANDLE || width <= 0 || height <= 0 || !AcquireHudPanel()) {
        return;
    }

    // The picture fills the whole panel image, stretched if its shape differs;
    // the panel in the headset gets the picture's own shape, which undoes the
    // stretch. (A partial image rectangle would depend on whether the runtime
    // counts rows from the top or the bottom, and SteamVR and OpenGL disagree.)
    g.hud_aspect = static_cast<float>(width) / static_cast<float>(height);
    const bool same_size = width == g.hud_width && height == g.hud_height;

    // Copy the bytes as they are (no sRGB conversion), as BlitToWindow does
    vsgl::RenderTarget &target = g.hud_targets[g.hud_image];
    const GLboolean srgb = glIsEnabled(GL_FRAMEBUFFER_SRGB);
    glDisable(GL_FRAMEBUFFER_SRGB);
    glDisable(GL_SCISSOR_TEST);
    (*glBindFramebuffer_p)(GL_READ_FRAMEBUFFER, 0);
    (*glBindFramebuffer_p)(GL_DRAW_FRAMEBUFFER, target.DrawFramebuffer());
    (*glBlitFramebuffer_p)(x, y, x + width, y + height, 0, 0, g.hud_width, g.hud_height,
            GL_COLOR_BUFFER_BIT, same_size ? GL_NEAREST : GL_LINEAR);
    (*glBindFramebuffer_p)(GL_FRAMEBUFFER, 0);
    if (srgb) {
        glEnable(GL_FRAMEBUFFER_SRGB);
    }
    g.hud_drawn = true;
}

void Recenter() {
    if (Active()) {
        VS_LOG(important_info, "OpenXR: recentring the view on the current head position");
    }
    g.recenter_pending = true;
}

void Shutdown() {
    StereoCamera::SetHudPanelHandler(nullptr, nullptr);
    g.hud_targets.clear();
    if (g.hud_swapchain != XR_NULL_HANDLE) {
        xrDestroySwapchain(g.hud_swapchain);
        g.hud_swapchain = XR_NULL_HANDLE;
    }
    for (Eye &eye : g.eyes) {
        eye.targets.clear();
        if (eye.swapchain != XR_NULL_HANDLE) {
            xrDestroySwapchain(eye.swapchain);
            eye.swapchain = XR_NULL_HANDLE;
        }
    }
    if (g.view_space != XR_NULL_HANDLE) {
        xrDestroySpace(g.view_space);
        g.view_space = XR_NULL_HANDLE;
    }
    if (g.local_space != XR_NULL_HANDLE) {
        xrDestroySpace(g.local_space);
        g.local_space = XR_NULL_HANDLE;
    }
    if (g.session != XR_NULL_HANDLE) {
        xrDestroySession(g.session);
        g.session = XR_NULL_HANDLE;
    }
    if (g.instance != XR_NULL_HANDLE) {
        xrDestroyInstance(g.instance);
        g.instance = XR_NULL_HANDLE;
    }
    g.running = false;
}

} // namespace XrDevice

#endif // VS_ENABLE_OPENXR
