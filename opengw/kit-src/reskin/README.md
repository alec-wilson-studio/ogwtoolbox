# The kit's reskin pack

`opengw/kit/gmod/kit-reskin.zip` repaints the client's own windows in the kit's look: night plate, hairline gold rule.
gMod (a separate DLL the kit player loads from `kit/gmod/` when it is there) swaps a texture for the file in the zip named
`GW.EXE_0x<CRC32>.dds`. This folder is the source of every file in that zip.

## Rebuild

    python3 opengw/kit-src/reskin/build.py

Needs Python 3 with numpy and Pillow. It writes `opengw/kit/gmod/kit-reskin.zip` and a PNG of each texture in `preview/`.
The same sources give the same zip, byte for byte.

- `draw.py`: the canvas, the shapes, the kit's colours, the DDS writer (32-bit, uncompressed, one level).
- `build.py`: one function per texture, under `@tex('<CRC32>', width, height, 'what it is')`. The look's shared numbers
  (how solid a window is, the second rule's strength, the ground colours) are at the top.

## Rules a texture must keep

- **The size** of the client's own texture. `build.py --check <texture dump folder>` compares each one with a dump.
- **Where the edges sit.** The client lays text and controls out from the stock art: a frame's rule goes where the stock
  frame's bright edge is (x 9 and 118, y 117 on a 128 px window body), not where it would look tidy.
- **The slices.** A 128 px window frame is drawn as nine pieces: 32 px corners as they are, the 64 px between them
  stretched. The title bar is three pieces with 16 px ends. So everything between the corners must be the same along the
  stretch (a rule, a flat fill), and anything with a shape (the size grip, a corner mark) stays inside a corner.
- **No pixel from a game file.** Everything is drawn by the code. Nothing here reads the client's art.

## Adding a texture

1. Find its hash: in a take, type `/kit dump on`, open the window, and look in `<toolbox folder>/texdump/`
   (`<CRC32>_<w>x<h>.dds`). The catalogue of what has been dumped so far is in the video kit, lane `11-client-textures`.
2. Check the hash is the same in a second run. A texture the client composes at run time (the text atlases) has a new
   hash each run and cannot be replaced. A few with a steady hash are still not swapped (the greyed push button,
   `D7AE3331`): only a take tells.
3. Check what else uses it. The client draws some small textures in the world too: a pack that replaces `1CE1DE6D`
   (the dark panel behind the Skills window's notice) also repaints walls and ground. A marked copy (flat colours) in a
   take shows every place a texture is drawn.
4. Add a function to `build.py`, rebuild, take stills before and after.

## The dialog icons (not in the zip)

The accept tick and the decline mark are four cells of a sheet (`3CC0F8B7`) that holds two dozen other marks. A pack has
to carry the whole sheet, and this pack redraws only those four, so the zip in the repository leaves the sheet alone.
For your own machine:

    python3 opengw/kit-src/reskin/build.py --icons-from <texture dump folder> --out /somewhere/kit-reskin.zip

takes the sheet from your own dump, redraws the four cells, and adds it. That zip holds the client's other marks: do not
commit it or pass it on.
