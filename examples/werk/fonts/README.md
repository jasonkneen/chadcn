# Standalone Werk fonts

[fonts.qrc](fonts.qrc) exposes one upright variable TrueType font per family and
its copyright and SIL Open Font License 1.1 notice under `:/werk/fonts/`.
All three include Latin characters and a Regular (400) instance. The files are
renamed, not modified or subsetted.

| Family | Resource filename | Google Fonts source | License |
| --- | --- | --- | --- |
| Inter | `Inter.ttf` | [Inter variable](https://raw.githubusercontent.com/google/fonts/main/ofl/inter/Inter%5Bopsz,wght%5D.ttf) | [Inter-OFL.txt](Inter-OFL.txt) |
| Bricolage Grotesque | `BricolageGrotesque.ttf` | [Bricolage Grotesque variable](https://raw.githubusercontent.com/google/fonts/main/ofl/bricolagegrotesque/BricolageGrotesque%5Bopsz,wdth,wght%5D.ttf) | [BricolageGrotesque-OFL.txt](BricolageGrotesque-OFL.txt) |
| JetBrains Mono | `JetBrainsMono.ttf` | [JetBrains Mono variable](https://raw.githubusercontent.com/google/fonts/main/ofl/jetbrainsmono/JetBrainsMono%5Bwght%5D.ttf) | [JetBrainsMono-OFL.txt](JetBrainsMono-OFL.txt) |

Inter and JetBrains Mono came directly from the linked `google/fonts` files.
Bricolage Grotesque came from a local OFL-licensed copy of
`BricolageGrotesque-VariableFont_opsz,wdth,wght.ttf` (version 1.001).
Each license is the `OFL.txt` from the corresponding Google Fonts directory.

Bricolage Grotesque's typographic family (name ID 16) is `Bricolage Grotesque`.
Its legacy family (ID 1) is `Bricolage Grotesque 96pt ExtraBold` because the
font defaults to weight 800 at 96 pt. Its named Regular instance uses
`wght=400`, `opsz=14`, `wdth=100`.
