#!/bin/sh
# Builds the vitaGL variant this port uses:  tools/build_vitagl.sh VITAGL_SOURCE   -> build/vgl/libvitaGL.a
# vitaGL (LGPL 3) is by Rinnegatamante: https://github.com/Rinnegatamante/vitaGL (commit a226645aa83088ec6824b3e2c695c9bdf5b51217). Unchanged source except that its messages go to
# our log (bh_vgl_log in src/gfx/gl_vita.c), and that the picture can be drawn smaller (bh_vgl_view): in the top left corner of the
# same buffer, which the Vita's display then stretches over the screen by itself; and the smaller copies of pictures over 1024 pixels wide are
# averages (made by us, bh_vgl_half) instead of every second pixel, and have their room from the start (bh_vgl_smaller). Compiled shaders are kept on the memory card, so only the first start compiles them.
set -e
cd "$(dirname "$0")/.."
SRC=${1:-${BH_HOME:-$HOME/blockheads-dev}/sdksrc/vitaGL}; export VITASDK=${VITASDK:-${BH_HOME:-$HOME/blockheads-dev}/vitasdk}; export PATH=$VITASDK/bin:$PATH
rm -rf build/vgl; mkdir -p build/vgl
cp -r "$SRC/Makefile" "$SRC/source" build/vgl/
cd build/vgl
find . -name '*.o' -delete
python3 - <<'PY'
p = 'source/utils/debug_utils.h'
s = open(p).read()
s += '\n#undef vgl_log\n#ifdef __cplusplus\nextern "C"\n#endif\nvoid bh_vgl_log(const char *fmt, ...);\n#define vgl_log bh_vgl_log\n'
open(p, 'w').write(s)

def change(p, *pairs):
    s = open(p).read()
    for a, b in pairs:
        assert s.count(a) == 1, (p, a, s.count(a))
        s = s.replace(a, b)
    open(p, 'w').write(s)
change('source/shared.h', ('struct display_queue_callback_data { void *addr; };', '''struct display_queue_callback_data { void *addr; int w, h; };
extern int bh_view_w, bh_view_h; // the part of the display's buffer that is drawn and shown'''))
change('source/gxm.c',
    ('int NEW_DISPLAY_WIDTH;', '''int bh_view_w = DISPLAY_WIDTH_DEF, bh_view_h = DISPLAY_HEIGHT_DEF;
static int bh_next_w, bh_next_h;
void bh_vgl_view(int w, int h) { bh_next_w = w; bh_next_h = h; } // from the next picture on; a size the display can show
int NEW_DISPLAY_WIDTH;'''),
    ('display_fb.width = DISPLAY_WIDTH;', 'display_fb.width = cb_data->w;'),
    ('display_fb.height = DISPLAY_HEIGHT;', 'display_fb.height = cb_data->h;'),
    ('queue_cb_data.addr = gxm_color_surfaces_addr[gxm_back_buffer_index];', '''queue_cb_data.addr = gxm_color_surfaces_addr[gxm_back_buffer_index];
		queue_cb_data.w = bh_view_w;
		queue_cb_data.h = bh_view_h;'''),
    ('	// Perform resolution change if there\'s one pending', '''	if (bh_next_w && is_rendering_display) {
		bh_view_w = bh_next_w;
		bh_view_h = bh_next_h;
		bh_next_w = 0;
		glViewport(gl_viewport.x, gl_viewport.y, gl_viewport.w, gl_viewport.h);
	}

	// Perform resolution change if there\'s one pending'''))
change('source/utils/gpu_utils.c',
    ('void gpu_alloc_texture(uint32_t w,', '''const void *bh_vgl_half; // the picture that is loaded, at half its size (RGBA, no gaps)
int bh_vgl_half_w, bh_vgl_half_h, bh_vgl_smaller; // smaller: this one will get smaller copies
void gpu_alloc_texture(uint32_t w,'''),
    ('''	const int tex_size = aligned_w * h * bpp;
	void *texture_data = gpu_alloc_mapped_for_gpu(tex_size);

	if (texture_data) {
		// Initializing texture data buffer
		if (data) {
			uint8_t *src = (uint8_t *)data;
			uint8_t *dst;
			if (fast_store) { // Internal Format and Data Format are the same, we can just use vgl_fast_memcpy for better performance
				if (aligned_w == w) { // Texture size is already aligned, we can use a single vgl_fast_memcpy for better performance
					vgl_fast_memcpy(texture_data, src, tex_size);
''', '''	const int tex_size = aligned_w * h * bpp;
	void *texture_data = gpu_alloc_mapped_for_gpu(bh_vgl_smaller ? tex_size + tex_size / 3 + 4096 : tex_size);

	if (texture_data) {
		// Initializing texture data buffer
		if (data) {
			uint8_t *src = (uint8_t *)data;
			uint8_t *dst;
			if (fast_store) { // Internal Format and Data Format are the same, we can just use vgl_fast_memcpy for better performance
				if (aligned_w == w) { // Texture size is already aligned, we can use a single vgl_fast_memcpy for better performance
					vgl_fast_memcpy(texture_data, src, tex_size);
'''),
    ('''			} else { // sceGxmTransferDownscale doesn't support higher sizes, so we go for CPU downscaling
''', '''			} else if (bh_vgl_half && bpp == 4 && bh_vgl_half_w == (int)curWidth / 2 && bh_vgl_half_h == (int)curHeight / 2 && curDstStride == curWidth / 2) {
				vgl_fast_memcpy(dstPtr, bh_vgl_half, bh_vgl_half_w * bh_vgl_half_h * 4);
			} else { // sceGxmTransferDownscale doesn't support higher sizes, so we go for CPU downscaling
''')
)
change('source/misc.c', ('''	vglSetViewport(gxm_context, x_port, x_scale, y_port, y_scale, z_port, z_scale);
	if (!skip_viewport_override) {''', '''	if (is_rendering_display && bh_view_w != DISPLAY_WIDTH) {
		const float fx = (float)bh_view_w / DISPLAY_WIDTH_FLOAT, fy = (float)bh_view_h / DISPLAY_HEIGHT_FLOAT;
		x_scale = (float)width * fx / 2.0f;
		x_port = (float)x * fx + x_scale;
		y_scale = -(float)height * fy / 2.0f;
		y_port = (float)bh_view_h - (float)y * fy + y_scale;
	}
	vglSetViewport(gxm_context, x_port, x_scale, y_port, y_scale, z_port, z_scale);
	if (!skip_viewport_override) {'''))
change('source/utils/glsl_utils.c', # calculations of ours with 16 bits, put before the texts that use them (src/gfx/lean.c)
    ('void glsl_translator_process(shader *s) {', 'const char *bh_vgl_sums;\nvoid glsl_translator_process(shader *s) {\n\tconst char *bh_sums = bh_vgl_sums && s->type == GL_FRAGMENT_SHADER && strstr(s->source, "gl_FragColor = bh_") ? bh_vgl_sums : "";'),
    ('	size += strlen(glsl_hdr);\n', '	size += strlen(glsl_hdr) + strlen(bh_sums);\n'),
    ('	strcat(s->source, glsl_hdr);\n', '	strcat(s->source, glsl_hdr);\n	strcat(s->source, bh_sums);\n'))
s = open('source/textures.c').read() # a picture in the chip's own order (src/gfx/turn.c): makes room for all its sizes and says where they begin
open('source/textures.c', 'w').write(s + '''
void *bh_vgl_turned(int w, int h, int levels) {
	texture *tex = &texture_slots[texture_units[server_texture_unit].tex_id[0]];
	uint32_t size = 0;
	for (int i = 0; i < levels; i++) size += (w >> i) * (h >> i) * 4;
	void *data = gpu_alloc_mapped_for_gpu(size);
	if (!data) return NULL;
	if (tex->status == TEX_VALID) gpu_free_texture_data(tex);
	tex->mip_count = levels;
	vglInitSwizzledTexture(&tex->gxm_tex, data, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, w, h, levels);
	tex->palette_data = NULL;
	tex->status = TEX_VALID;
	tex->data = data;
	tex->last_frame = OBJ_NOT_USED;
	vglSetTexUMode(&tex->gxm_tex, tex->u_mode);
	vglSetTexVMode(&tex->gxm_tex, tex->v_mode);
	vglSetTexMinFilter(&tex->gxm_tex, tex->min_filter);
	vglSetTexMagFilter(&tex->gxm_tex, tex->mag_filter);
	vglSetTexMipFilter(&tex->gxm_tex, tex->mip_filter);
	vglSetTexLodBias(&tex->gxm_tex, tex->lod_bias);
	vglSetTexMipmapCount(&tex->gxm_tex, tex->use_mips ? tex->mip_count : 0);
	return data;
}
''')
change('source/tests.c',
    ('''		active_w = DISPLAY_WIDTH;
		active_h = DISPLAY_HEIGHT;
''', '''		active_w = bh_view_w;
		active_h = bh_view_h;
'''),
    ('''	region.y = active_h - region.gl_y - region.gl_h;
''', '''	region.y = active_h - region.gl_y - region.gl_h;
	if (is_rendering_display && bh_view_w != DISPLAY_WIDTH) {
		region.x = region.x * bh_view_w / DISPLAY_WIDTH;
		region.w = (region.gl_w * bh_view_w + DISPLAY_WIDTH - 1) / DISPLAY_WIDTH;
		region.h = (region.gl_h * bh_view_h + DISPLAY_HEIGHT - 1) / DISPLAY_HEIGHT;
		region.y = (int)active_h - region.gl_y * bh_view_h / DISPLAY_HEIGHT - region.h;
	}
'''))
PY
make -j4 HAVE_GLSL_SUPPORT=1 HAVE_SHADER_CACHE=1 HAVE_SHARK_LOG=1 LOG_ERRORS=1 NO_SPLASHSCREEN=1 CC="arm-vita-eabi-gcc -std=gnu17" > build.log 2>&1 || { tail -20 build.log; exit 1; }
ls -la libvitaGL.a
