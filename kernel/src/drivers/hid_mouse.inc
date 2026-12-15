/* USB HID relative mouse, one input report. Offsets exclude the optional
 * report ID. Unknown layouts on a boot interface use the boot protocol. */
struct hid_wheel_field {
    uint16_t offset;
    uint8_t width;
};

struct hid_mouse_layout {
    struct hid_wheel_field wheel, pan;
    uint16_t x, y, buttons, bytes;
    uint8_t width, button_count, id;
};

static uint16_t hid_mouse_report_size(const uint8_t *config, unsigned length, uint8_t interface) {
    bool selected = false;
    for (unsigned i = 0; i + 2 <= length; ) {
        unsigned n = config[i], type = config[i+1];
        if (n < 2 || n > length - i) return 0;
        if (type == 4) selected = n >= 9 && config[i+2] == interface && config[i+3] == 0;
        if (selected && type == 0x21 && n >= 9) {
            unsigned count = config[i+5];
            if (6 + 3*count > n) return 0;
            for (unsigned j = 6; j < 6 + 3*count; j += 3)
                if (config[i+j] == 0x22)
                    return config[i+j+1] | ((uint16_t)config[i+j+2] << 8);
        }
        i += n;
    }
    return 0;
}

static bool hid_mouse_parse(const uint8_t *data, unsigned length, unsigned packet,
                            struct hid_mouse_layout *out) {
    struct hid_mouse_layout layout = {0};
    unsigned page = 0, size = 0, count = 0, depth = 0, bits = 0;
    unsigned usages[16], used = 0, first = 0, last = 0;
    bool mouse = false, have_x = false, have_y = false, negative = false;
    for (unsigned i = 0; i < length; ) {
        unsigned prefix = data[i++], n = prefix & 3, tag = prefix & 0xfc;
        if (n == 3) n = 4;
        if (prefix == 0xfe || n > length-i) return false;
        uint32_t value = 0;
        for (unsigned j = 0; j < n; j++) value |= (uint32_t)data[i++] << (8*j);
        switch (tag) {
        case 0x04: page = value; break;
        case 0x14: negative = n && (value & (1u << (8*n-1))); break;
        case 0x74: size = value; break;
        case 0x94: count = value; break;
        case 0x84:
            if (!value || value > 255 || (layout.id ? layout.id != value : bits != 0)) return false;
            layout.id = value;
            break;
        case 0xa4: case 0xb4: case 0xa8: return false; /* Push, Pop, Delimiter */
        case 0x08:
            if (used == 16 || n == 4) return false;
            usages[used++] = value;
            break;
        case 0x18: first = value; break;
        case 0x28: last = value; break;
        case 0xa0:
            if (!depth) {
                if (mouse || value != 1 || page != 1 || used != 1 || usages[0] != 2) return false;
                mouse = true;
            }
            depth++;
            break;
        case 0xc0:
            if (!depth) return false;
            depth--;
            break;
        case 0x80: /* Input fields only. Output and Feature have separate offsets. */
            if (!depth || !size || size > 32 || !count || count > 64 || size*count > 512-bits)
                return false;
            if ((value & 3) == 2 && page == 9 && !layout.button_count) {
                if (size != 1 || first != 1 || last < count) return false;
                layout.buttons = bits;
                layout.button_count = count > 3 ? 3 : count;
            }
            if ((value & 3) == 2 && (page == 1 || page == 0x0c)) {
                for (unsigned k = 0; k < used && k < count; k++) {
                    /* Generic Desktop Wheel and Consumer AC Pan may have
                     * different widths from the axes and from each other. */
                    struct hid_wheel_field *field = NULL;
                    if (page == 1 && usages[k] == 0x38) field = &layout.wheel;
                    if (page == 0x0c && usages[k] == 0x238) field = &layout.pan;
                    if (field && !field->width && (value & 4) && negative && size >= 2 && size <= 16) {
                        field->offset = bits + k*size;
                        field->width = size;
                    }
                    if (page != 1 || (usages[k] != 0x30 && usages[k] != 0x31)) continue;
                    if (!(value & 4) || !negative || size < 8 || size > 16 ||
                        (layout.width && layout.width != size)) return false;
                    layout.width = size;
                    if (usages[k] == 0x30) {
                        if (have_x) return false;
                        have_x = true;
                        layout.x = bits + k*size;
                    } else {
                        if (have_y) return false;
                        have_y = true;
                        layout.y = bits + k*size;
                    }
                }
            }
            bits += size*count;
            break;
        default:
            if ((prefix & 12) == 12 || (!(prefix & 12) && tag != 0x90 && tag != 0xb0)) return false;
        }
        if (!(prefix & 12)) used = first = last = 0; /* Main consumes local items. */
    }
    layout.bytes = (bits+7)/8 + (layout.id != 0);
    if (depth || !have_x || !have_y || !layout.button_count || layout.bytes > packet) return false;
    *out = layout;
    return true;
}

static unsigned hid_mouse_bits(const uint8_t *data, unsigned bit, unsigned width) {
    unsigned value = 0;
    for (unsigned i = 0; i < width; i++, bit++)
        value |= ((data[bit/8] >> (bit%8)) & 1u) << i;
    return value;
}

static int32_t hid_mouse_delta(const uint8_t *data, unsigned bit, unsigned width) {
    int32_t value = (int32_t)hid_mouse_bits(data, bit, width);
    return value & (1 << (width-1)) ? value - (1 << width) : value;
}

static int32_t hid_wheel_delta(const uint8_t *data, struct hid_wheel_field field) {
    return field.width ? hid_mouse_delta(data, field.offset, field.width) : 0;
}
