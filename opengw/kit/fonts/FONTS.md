# Kit fonts

Every `.ttf` / `.otf` in this folder is loaded at start and reached from code with `Font("file-stem")`
(for example `Font("cinzel-700")`). The seven names the `Face` enum uses are marked "enum".

All files are under the SIL Open Font License 1.1; the licence texts are in `licences/`. The OFL lets the fonts be
bundled and redistributed with software as long as the licence text travels with them and they are not sold on their own.

"Used": site = wilson.studio (Grenth's Gauntlet pages unless noted), kit = the video kit's HTML/CSS mockups.
"Form": official = the foundry's own file, byte for byte; subset = cut down with `pyftsubset` (only done where the
licence reserves no font name); instance = one weight taken from the variable font with `fontTools.varLib.instancer`.

| File | Family | Weight / style | Used | Form | Licence text | Source |
|---|---|---|---|---|---|---|
| `cinzel.ttf` (enum CINZEL) | Cinzel | 400 | neither asks for 400 (kept: the enum's name) | official | `OFL-Cinzel.txt` | https://github.com/NDISCOVER/Cinzel/blob/master/fonts/ttf/Cinzel-Regular.ttf |
| `cinzel-500.ttf` | Cinzel | 500 | both | instance (wght=500; no static Medium exists upstream) | `OFL-Cinzel.txt` | https://github.com/google/fonts/tree/main/ofl/cinzel (`Cinzel[wght].ttf`) |
| `cinzel-700.ttf` | Cinzel | 700 | both (the kit's titles) | official | `OFL-Cinzel.txt` | https://github.com/NDISCOVER/Cinzel/blob/master/fonts/ttf/Cinzel-Bold.ttf |
| `baskerville.ttf` (enum BASK) | Libre Baskerville 2.005 | 400 | both | official | `OFL-LibreBaskerville.txt` | https://github.com/impallari/Libre-Baskerville/tree/master/fonts/ttf (`LibreBaskerville-Regular.ttf`) |
| `baskerville-italic.ttf` (enum BASK_ITALIC) | Libre Baskerville | 400 italic | both | official | `OFL-LibreBaskerville.txt` | same folder, `LibreBaskerville-Italic.ttf` |
| `baskerville-700.ttf` | Libre Baskerville | 700 | both | official | `OFL-LibreBaskerville.txt` | same folder, `LibreBaskerville-Bold.ttf` |
| `baskerville-700-italic.ttf` | Libre Baskerville | 700 italic | both (declared; rarely set) | official | `OFL-LibreBaskerville.txt` | same folder, `LibreBaskerville-BoldItalic.ttf` |
| `barlow-600.ttf` (enum BARLOW) | Barlow Semi Condensed (not plain Barlow) | 600 | both | subset (Google Fonts' Latin web subset, as it was; unchanged) | `OFL-BarlowSemiCondensed.txt` | Google Fonts web font, family "Barlow Semi Condensed" |
| `barlow-semicond-500.ttf` | Barlow Semi Condensed | 500 | both | subset | `OFL-BarlowSemiCondensed.txt` | https://github.com/google/fonts/tree/main/ofl/barlowsemicondensed (`BarlowSemiCondensed-Medium.ttf`) |
| `barlow-semicond-500-italic.ttf` | Barlow Semi Condensed | 500 italic | both (declared; a few kit labels) | subset | `OFL-BarlowSemiCondensed.txt` | same folder, `BarlowSemiCondensed-MediumItalic.ttf` |
| `barlow-semicond-600.ttf` | Barlow Semi Condensed | 600 | both | subset | `OFL-BarlowSemiCondensed.txt` | same folder, `BarlowSemiCondensed-SemiBold.ttf` |
| `barlow-semicond-600-italic.ttf` | Barlow Semi Condensed | 600 italic | both (declared; a few kit labels) | subset | `OFL-BarlowSemiCondensed.txt` | same folder, `BarlowSemiCondensed-SemiBoldItalic.ttf` |
| `plexmono.ttf` (enum MONO) | IBM Plex Mono 2.3 | 400 | both | official | `OFL-IBMPlexMono.txt` | https://github.com/google/fonts/tree/main/ofl/ibmplexmono (`IBMPlexMono-Regular.ttf`) |
| `plexmono-400-italic.ttf` | IBM Plex Mono | 400 italic | both (declared; a few kit lines) | official | `OFL-IBMPlexMono.txt` | same folder, `IBMPlexMono-Italic.ttf` |
| `metamorphous-400.ttf` | Metamorphous | 400 | site (page heads, numerals) | official | `OFL-Metamorphous.txt` | https://github.com/google/fonts/tree/main/ofl/metamorphous (`Metamorphous-Regular.ttf`) |
| `anton-400.ttf` | Anton | 400 | site (the pause plate, the home page's big lines) | subset | `OFL-Anton.txt` | https://github.com/google/fonts/tree/main/ofl/anton (`Anton-Regular.ttf`) |
| `inter-400.ttf` | Inter 4.1 | 400 | site (every page outside Grenth's Gauntlet) | subset | `OFL-Inter.txt` | https://github.com/rsms/inter/releases/tag/v4.1 (`extras/ttf/Inter-Regular.ttf`) |
| `inter-700.ttf` | Inter 4.1 | 700 | site (asked for by the CSS; the site itself only loads 400 and lets the browser fake bold) | subset | `OFL-Inter.txt` | same release, `extras/ttf/Inter-Bold.ttf` |
| `cascadiamono-400.ttf` | Cascadia Mono 2407.24 | 400 | site (code and mono text outside Grenth's Gauntlet) | official | `OFL-CascadiaMono.txt` | https://github.com/microsoft/cascadia-code/releases/tag/v2407.24 (`ttf/static/CascadiaMono-Regular.ttf`) |
| `pelagiad-400.ttf` | Pelagiad | 400 | declared by the kit (`base/fonts.css`) and shipped in the site's `public/fonts`, but no rule in either sets text in it yet | official | `OFL-Pelagiad.txt` | https://github.com/isaskar/Pelagiad (`Pelagiad.ttf`) |
| `roman.otf` (enum ROMAN) | Domitian 1.0.1 | 400 | kit (milestone screens, where the mockups use P052) | subset | `COPYING-Domitian.txt` | https://ctan.org/pkg/domitian (`opentype/Domitian-Roman.otf`) |
| `roman-italic.otf` (enum ROMAN_ITALIC) | Domitian | 400 italic | kit (milestone screens) | subset | `COPYING-Domitian.txt` | same package, `Domitian-Italic.otf` |
| `roman-700.otf` | Domitian | 700 | kit (milestone "complete" screens use P052 Bold) | subset | `COPYING-Domitian.txt` | same package, `Domitian-Bold.otf` |

## Notes

- **Reserved font names.** Libre Baskerville, IBM Plex ("Plex"), Metamorphous, Cascadia ("Cascadia Code") and Pelagiad
  ("Pelagiad.ttf") reserve their names: a changed file may not keep the name. Those files are therefore the official ones,
  unchanged (only the file on disk is renamed). Do not subset or convert them. Cinzel, Barlow, Anton, Inter and Domitian
  reserve no name, so they may be subset.
- **Roman is Domitian, not P052.** `roman.otf` and `roman-italic.otf` used to be URW "P052" copied from the system's
  `gsfonts`. P052 is under the GNU Affero GPL 3 with an exception that only covers embedding in PostScript/PDF documents.
  Domitian is the same URW Palatino-style design (same widths, glyph for glyph, in the Latin range) and its author offers
  it under the OFL 1.1 as one of three choices; we take the OFL. `COPYING-Domitian.txt` is its whole licence file.
- **Subsets** keep Basic Latin, Latin-1, Latin Extended-A, general punctuation (curly quotes, dashes, ellipsis), the euro
  and trade mark signs, the four arrows and the minus sign.
- **Pelagiad** has no glyphs for these Latin-1 characters: `¢ £ ¤ ¥ ¦ § © ª « ¬ ® ¯ ± ² ³ µ ¶ · ¸ ¹ º » ¼ ½ ¾ Ð × Þ ð ÷ þ`.
  It also draws small for its point size (about 80% of the others).
- Not here: the kit's milestone and 08 mockups also use URW C059, URW Bookman and Z003. They are under the same Affero GPL
  as P052 and are not on the site, so they are left out.
- The files are rebuilt from the sources by `./local`; the specimen sheet is
  `10-in-client/fonts/specimen.png` in the video kit.
