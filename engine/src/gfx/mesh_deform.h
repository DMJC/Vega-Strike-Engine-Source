/*
 * mesh_deform.h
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
#ifndef VEGA_STRIKE_ENGINE_GFX_MESH_DEFORM_H
#define VEGA_STRIKE_ENGINE_GFX_MESH_DEFORM_H

/**
 * Deforms animated meshes on the GPU: a compute shader writes the posed
 * vertices into the buffer the mesh is drawn from, so every material, pass and
 * shader draws the pose without knowing about it. Needs OpenGL 4.3; without it
 * meshes stay at rest.
 *
 * The buffer belongs to the loaded file, which all its users share: pose it
 * right before drawing it.
 */

class Mesh;
class MeshPose;

bool MeshDeformSupported();

/// Poses a mesh (one without animation is left alone). Returns whether it was posed.
bool DeformMesh(Mesh &mesh, const MeshPose &pose);

#endif //VEGA_STRIKE_ENGINE_GFX_MESH_DEFORM_H
