/* Build: gcc -std=gnu11 -I main -I components/klm_pclink/include -I components/klm_protocol/include -I test/stubs
   tools/preview/make_klmdash.c main/settings.c main/layout.c main/actions.c main/lang.c main/channels.c main/pc_link_server.c
   components/klm_pclink/klm_pclink.c components/klm_protocol/klm_protocol.c -lm -o make_klmdash
   Run: ./make_klmdash examples/KLM_cadrans_sombre.klmdash */
/* Builds a .klmdash (KLM Studio page file) with the dash's own code: defaults, the gauges model
   on page 1, dark style. Then decodes it back and prints what a dash would keep. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "klm_pclink.h"
#include "pc_link_server.h"
#include "settings.h"
unsigned char g_nvs_blob[65536];
size_t g_nvs_len;
int64_t g_fake_us;
int main(int argc, char** argv) {
	dash_settings_t s;
	settings_defaults(&s);
	settings_preset_gauges(&s, 0);
	snprintf(s.page_name[0], PAGE_NAME_LEN, "CADRANS");
	s.flat_style = STYLE_DARK;
	s.demo = false;
	pcl_settings_t w;
	pcs_to_wire(&s, &w);
	static uint8_t buf[PCL_SETTINGS_MAX_BYTES];
	const size_t n = pcl_settings_encode(&w, buf, sizeof(buf));
	FILE* f = fopen(argv[1], "wb");
	if (!n || !f || fwrite(buf, 1, n, f) != n) return 1;
	fclose(f);
	/* check: what KLM Studio reads, then what the dash keeps */
	pcl_settings_t r;
	if (!pcl_settings_decode(buf, n, &r)) return 2;
	dash_settings_t out;
	pcs_from_wire(&r, &s, &out);
	printf("%zu bytes, version %u, style %u, demo %d\n", n, (unsigned)r.version, out.flat_style, out.demo);
	for (int p = 0; p < USER_PAGES; p++) {
		printf("page %d %-9s %2d items:", p + 1, out.page_name[p], out.pages[p].count);
		for (int i = 0; i < out.pages[p].count && p == 0; i++) {
			const layout_item_t* it = &out.pages[p].items[i];
			printf(" [t%u %u,%u %ux%u id%u]", it->type, it->x, it->y, it->w, it->h, it->id);
		}
		printf("\n");
	}
	return out.pages[0].count == 13 ? 0 : 3;
}
