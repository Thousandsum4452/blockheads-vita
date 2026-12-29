How the effects look to a Cg compiler: vitaGL's own translator (source/utils/glsl_utils.c, source/utils/preprocessor) built for a PC with
`shared.h` in place of vitaGL's, then NVIDIA's `cgc` (package nvidia-cg-toolkit), which speaks the language the Vita's compiler was made from.
`ops.sh` counts the calculations per pixel, the game's own effect and ours, in 32 and in 16 bits. The game's texts are read from the player's copy (/tmp/shd).

0.12.4: a third column "s", the versions with smooth blocks (`lean_simple`). `run` is built from translate.c, build/vgl/source/utils/glsl_utils.c and utils/preprocessor/*.cpp (with a small vitaGL.h and vitasdk.h that only have the types).
