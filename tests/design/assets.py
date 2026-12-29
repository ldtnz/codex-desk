"""Regenerate the checked-in panel assets on Linux with Pillow, Cairo and librsvg."""
import argparse
import ctypes as C
from io import StringIO
from pathlib import Path

from PIL import ImageFont

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('inter', type=Path, help='Inter variable TTF with optical size and weight axes')
parser.add_argument('--output', type=Path, default=Path(__file__).resolve().parents[2] / 'main/fonts/desk_display.h')
args = parser.parse_args()
inter = args.inter.expanduser()
defs = StringIO()
print('/* Generated with tests/design/assets.py. Inter is covered by Inter-OFL.txt. */',file=defs)
print('#pragma once',file=defs)
print('#include "lvgl.h"', file=defs)

def dump_bytes(name, data):
    print('static const uint8_t ' + name + '[] = {', file=defs)
    for pos in range(0,len(data),32):
        print('  ' + ','.join(map(str,data[pos:pos+32])) + ',',file=defs)
    print('};',file=defs)

def make_font(name, size, weight, text, fixed_digits=False):
    f=ImageFont.truetype(inter,size)
    f.set_variation_by_axes([min(size,32),weight])
    asc,desc=f.getmetrics()
    chars=sorted(set(text))
    values=[]
    rows=[]
    for c in chars:
        mask,(dx,dy)=f.getmask2(c, mode='L',anchor='ls')
        w,h=mask.size
        adv=round(f.getlength(c))
        if fixed_digits and c.isdigit():
            adv=round(f.getlength('0'))
            l,_,r,_=mask.getbbox()
            dx=(adv-r-l)//2
        if fixed_digits and c==':':
            dy=round((-h-size*.73)/2)
        rows.append((len(values),adv*16,w,h,dx,-dy-h))
        bitmap = [(p+8)//17 for p in mask]
        if len(bitmap)%2: bitmap.append(0)
        values.extend((a<<4)|b for a,b in zip(bitmap[::2],bitmap[1::2]))
    dump_bytes(name+'_bitmap', values)
    print(f'static const lv_font_fmt_txt_glyph_dsc_t {name}_dsc[] = {{ {{0}},', file=defs)
    for row in rows:
        print('  {'+','.join(map(str,row))+'},',file=defs)
    print('};',file=defs)
    code=ord(chars[0])
    deltas=','.join(str(ord(c)-code) for c in chars)
    print(f'''
static const uint16_t {name}_points[] = {{ {deltas} }};
static const lv_font_fmt_txt_cmap_t {name}_cmap[] = {{{{
  .range_start={code}, .range_length={ord(chars[-1])-code+1}, .glyph_id_start=1,
  .unicode_list={name}_points, .list_length={len(chars)}, .type=LV_FONT_FMT_TXT_CMAP_SPARSE_TINY
}}}};
static lv_font_fmt_txt_glyph_cache_t {name}_cache;
static const lv_font_fmt_txt_dsc_t {name}_fmt = {{
  .glyph_bitmap={name}_bitmap, .glyph_dsc={name}_dsc, .cmaps={name}_cmap, .cmap_num=1,
  .bpp=4, .cache=&{name}_cache
}};
static const lv_font_t {name} = {{
  .get_glyph_dsc=lv_font_get_glyph_dsc_fmt_txt, .get_glyph_bitmap=lv_font_get_bitmap_fmt_txt,
  .line_height={asc+desc}, .base_line={desc}, .dsc=&{name}_fmt
}};''',file=defs)

def svg_mask(n):
    ptr=C.c_void_p
    def function(lib, name, args, restype):
        f=getattr(lib,name)
        f.argtypes=args
        f.restype=restype
        return f
    cairo=C.CDLL('libcairo.so.2')
    rsvg=C.CDLL('librsvg-2.so.2')
    raw=Path(__file__).with_name('codex.svg').read_bytes().replace(b'1em',b'24')
    handle=function(rsvg,'rsvg_handle_new_from_data',[C.c_char_p,C.c_size_t,ptr],ptr)(raw,len(raw),None)
    assert handle
    surf=function(cairo,'cairo_image_surface_create',[C.c_int]*3,ptr)(0,n,n)
    ctx=function(cairo,'cairo_create',[ptr],ptr)(surf)
    function(cairo,'cairo_scale',[ptr,C.c_double,C.c_double],None)(ctx,n/24,n/24)
    assert function(rsvg,'rsvg_handle_render_cairo',[ptr,ptr],C.c_int)(handle,ctx)
    function(cairo,'cairo_surface_flush',[ptr],None)(surf)
    p=function(cairo,'cairo_image_surface_get_data',[ptr],ptr)(surf)
    data=C.string_at(p,n*n*4)[3::4]
    assert max(data)==255 and min(data)==0
    dump_bytes('symbol_'+str(n),data)
    function(cairo,'cairo_destroy',[ptr],None)(ctx)
    function(cairo,'cairo_surface_destroy',[ptr],None)(surf)
    function(rsvg,'g_object_unref',[ptr],None)(handle)

digits='0123456789:'
text=''.join(chr(c) for c in range(32,127))
for size in (26,36,80):
    svg_mask(size)
latin = text+''.join(chr(c) for c in range(160,256))
make_font('desk_time',64,565,digits,True)
make_font('desk_hero',48,565,text)
make_font('desk_title',42,575,text)
make_font('desk_compact',35,575,text)
make_font('desk_post',22,515,latin)
make_font('desk_body',18,505,latin)
make_font('desk_small',16,490,latin)
args.output.write_text(defs.getvalue(), encoding='utf-8')
