#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#include <ass.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <hb-ft.h>

static void shape_arabic(const char *font_data, long font_size) {
  FT_Library library;
  FT_Face face;
  assert(FT_Init_FreeType(&library) == 0);
  assert(FT_New_Memory_Face(library, (const unsigned char *)font_data, font_size, 0, &face) == 0);
  assert(FT_Set_Pixel_Sizes(face, 0, 32) == 0);

  hb_font_t *font = hb_ft_font_create_referenced(face);
  hb_buffer_t *buffer = hb_buffer_create();
  hb_buffer_set_direction(buffer, HB_DIRECTION_RTL);
  hb_buffer_set_script(buffer, HB_SCRIPT_ARABIC);
  hb_buffer_set_language(buffer, hb_language_from_string("ar", -1));
  /* This Noto Sans Arabic font joins lam and alef with contextual glyphs. */
  hb_buffer_add_utf8(buffer, "\xD9\x84\xD8\xA7", -1, 0, -1);
  hb_shape(font, buffer, NULL, 0);
  unsigned count;
  const hb_glyph_info_t *glyphs = hb_buffer_get_glyph_infos(buffer, &count);
  assert(count == 2 && glyphs[0].cluster == 2 && glyphs[1].cluster == 0);
  assert(glyphs[0].codepoint && glyphs[0].codepoint != FT_Get_Char_Index(face, 0x0627));
  assert(glyphs[1].codepoint && glyphs[1].codepoint != FT_Get_Char_Index(face, 0x0644));
  assert(hb_buffer_get_glyph_positions(buffer, NULL)[0].x_advance > 0);

  hb_buffer_destroy(buffer);
  hb_font_destroy(font);
  FT_Done_Face(face);
  FT_Done_FreeType(library);
}

static void render_ass(const char *font_data, int font_size) {
  char script[] =
      "[Script Info]\nScriptType: v4.00+\nPlayResX: 640\nPlayResY: 360\nScaledBorderAndShadow: yes\n"
      "[V4+ Styles]\n"
      "Format: Name, Fontname, Fontsize, PrimaryColour, Alignment\n"
      "Style: Default,Noto Sans Arabic,32,&H00FFFFFF,2\n"
      "[Events]\n"
      "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
      "Dialogue: 0,0:00:00.00,0:00:02.00,Default,,0,0,0,,\xD8\xB3\xD9\x84\xD8\xA7\xD9\x85\n";
  ASS_Library *library = ass_library_init();
  assert(library);
  ass_add_font(library, "NotoSansArabic.ttf", font_data, font_size);
  ASS_Renderer *renderer = ass_renderer_init(library);
  assert(renderer);
  ass_set_frame_size(renderer, 640, 360);
  ass_set_fonts(renderer, NULL, NULL, ASS_FONTPROVIDER_NONE, NULL, 1);
  ASS_Track *track = ass_read_memory(library, script, sizeof script - 1, NULL);
  assert(track && track->n_events == 1);
  unsigned ink = 0;
  for (ASS_Image *image = ass_render_frame(renderer, track, 1000, NULL); image; image = image->next)
    for (int y = 0; y < image->h; y++)
      for (int x = 0; x < image->w; x++)
        ink += image->bitmap[y * image->stride + x] != 0;
  assert(ink > 0);
  assert(ass_render_frame(renderer, track, 2500, NULL) == NULL);

  ass_free_track(track);
  ass_renderer_done(renderer);
  ass_library_done(library);
}

int main(int argc, char **argv) {
  assert(argc == 2);
  FILE *font = fopen(argv[1], "rb");
  assert(font);
  assert(fseek(font, 0, SEEK_END) == 0);
  long size = ftell(font);
  assert(size > 0 && size < 24 * 1024 * 1024);
  rewind(font);
  char *data = malloc((size_t)size);
  assert(data && fread(data, 1, (size_t)size, font) == (size_t)size);
  fclose(font);
  shape_arabic(data, size);
  render_ass(data, (int)size);
  free(data);
  puts("Arabic shaping and ASS rendering passed");
  return 0;
}
