# Characters as skinned meshes

The knight and the goblin are drawn as one textured mesh each, moved by a skeleton, instead of voxel parts.
`--characters voxel` brings the voxel figures back; the painted renderer still uses them.

How a character is made:

1. A reference picture (clean painted illustration, flat light, arms held out) is turned into a textured model of
   about 20,000 triangles by 3D AI Studio (model `prism-game`). The model stands 1 unit tall, centred, facing +z.
2. Textures are cut to 2048 (colour) and 1024 (metal and roughness), which leaves about 1 MB per model.
3. `tools/characters/rig.py in.glb out.glb joints.json` (Blender, as the `bpy` Python module or `blender -b`) gives it
   eleven bones and skin weights. The joint places are read off a front view and kept in `tools/characters/`.
   Blender's automatic weights fail on generated meshes, so the script finds them on a voxel-remeshed stand-in and
   carries them over.
4. The result goes to `assets/characters/`. `SkinnedModel.cpp` loads it, `Renderer::drawSkinned` draws it with
   `shaders/skinned.*`: the model's own texture under the game's light, sun shadows, lamps and fog; where its metal
   map says steel it mirrors sky and ground.
5. `Game::drawActor` turns the same walk, attack and hurt numbers that move the voxel parts into bone poses, and hangs
   the voxel weapons in the hands. `ActorDef::skin`, `skinScale` (height in meters) and `skinHang` set it up in
   `buildActorModels`.

The knight, wizard, thief, priest, goblin and troll are done this way. Not done: the bestiary, weapons as meshes, the painted renderer, a simpler mesh at a distance.
