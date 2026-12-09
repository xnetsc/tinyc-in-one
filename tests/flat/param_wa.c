/* Parameter battery probe: an archive member nothing refers
   to; only -Wl,-whole-archive pulls its bytes into the image. */
char param_wa_marker[] = "TINYC-WA-MARKER";
