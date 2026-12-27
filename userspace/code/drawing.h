/* Both transports share the same bounded drawing protocol. */
static int primitive(struct desk_canvas *target, char *line) {
    char *p = line + 1;
    if (*line != 'T' && *line != 'R') return -1;
    long fields[5];
    for (unsigned i = 0; i < (*line == 'T' ? 4u : 5u); ++i) {
        if (*p != ' ') return -1;
        char *end;
        fields[i] = strtol(++p, &end, 10);
        if (p == end || fields[i] < 0 || fields[i] > (i ? 16384 : 0xffffff)) return -1;
        p = end;
    }
    int x = fields[1], y = fields[2];
    if (*line == 'R') {
        desk_fill(target, (struct desk_rect){x, y, fields[3], fields[4]}, fields[0]);
    } else if (*p == ' ') {
        const struct desk_font *font = fields[3] == 1 ? &desk_font_16 :
            fields[3] == 2 ? &desk_font_20 : &desk_font_mono_16;
        desk_text(target, font, x, y, p + 1, fields[0]);
    } else return -1;
    return 0;
}
