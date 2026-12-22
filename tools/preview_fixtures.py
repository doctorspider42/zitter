"""Small files of every kind the file preview shows, made without any library."""

import io
import json
import struct
import zipfile
import zlib

XML = '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>'
OFFICE = "http://schemas.openxmlformats.org/officeDocument/2006/relationships"
NAMES = {
    "a": "http://schemas.openxmlformats.org/drawingml/2006/main",
    "r": OFFICE,
    "w": "http://schemas.openxmlformats.org/wordprocessingml/2006/main",
    "p": "http://schemas.openxmlformats.org/presentationml/2006/main",
    "wp": "http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing",
}
SPACES = " ".join(f'xmlns:{key}="{value}"' for key, value in NAMES.items())


def package(files):
    stream = io.BytesIO()
    with zipfile.ZipFile(stream, "w", zipfile.ZIP_DEFLATED) as archive:
        for name, content in files.items():
            archive.writestr(name, content)
    return stream.getvalue()


def relations(*items):
    rows = "".join(
        f'<Relationship Id="{key}" Type="{OFFICE}/{kind}" Target="{target}"'
        f'{" TargetMode=" + chr(34) + "External" + chr(34) if "://" in target else ""}/>'
        for key, kind, target in items)
    return (f'{XML}<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/'
            f'relationships">{rows}</Relationships>')


def png(width=64, height=40):
    rows = b"".join(b"\0" + b"".join(bytes((75 + x * 2, 64 + y * 3, 217)) for x in range(width))
                    for y in range(height))

    def part(kind, data):
        return (struct.pack(">I", len(data)) + kind + data
                + struct.pack(">I", zlib.crc32(kind + data)))
    return (b"\x89PNG\r\n\x1a\n" + part(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
            + part(b"IDAT", zlib.compress(rows)) + part(b"IEND", b""))


THEME = f"""{XML}<a:theme {SPACES} name="Zitter"><a:themeElements><a:clrScheme name="Zitter">
<a:dk1><a:sysClr val="windowText" lastClr="16141C"/></a:dk1><a:lt1><a:sysClr val="window" lastClr="FFFFFF"/></a:lt1>
<a:dk2><a:srgbClr val="2A2638"/></a:dk2><a:lt2><a:srgbClr val="F5F3EF"/></a:lt2>
<a:accent1><a:srgbClr val="4B40D9"/></a:accent1><a:accent2><a:srgbClr val="C2410C"/></a:accent2>
<a:accent3><a:srgbClr val="1D7A46"/></a:accent3><a:accent4><a:srgbClr val="A3328A"/></a:accent4>
<a:accent5><a:srgbClr val="D7FF3F"/></a:accent5><a:accent6><a:srgbClr val="8C8678"/></a:accent6>
<a:hlink><a:srgbClr val="0563C1"/></a:hlink><a:folHlink><a:srgbClr val="954F72"/></a:folHlink></a:clrScheme>
<a:fontScheme name="Zitter"><a:majorFont><a:latin typeface="Georgia"/></a:majorFont>
<a:minorFont><a:latin typeface="Helvetica Neue"/></a:minorFont></a:fontScheme>
<a:fmtScheme name="Zitter"><a:fillStyleLst><a:solidFill><a:schemeClr val="phClr"/></a:solidFill>
<a:solidFill><a:schemeClr val="phClr"/></a:solidFill><a:solidFill><a:schemeClr val="phClr"/></a:solidFill></a:fillStyleLst>
<a:bgFillStyleLst><a:solidFill><a:schemeClr val="phClr"/></a:solidFill></a:bgFillStyleLst></a:fmtScheme>
</a:themeElements></a:theme>"""


def xlsx():
    head = '<worksheet xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main">'
    names = ["Region", "Sprzedaż", "Udział", "Data", "Zysk"]
    shared = names + ["Północ", "Południe", "Wschód", "Zachód", "Raport kwartalny", "Razem"]

    def cell(place, value, style=0, kind=""):
        return f'<c r="{place}" s="{style}"{kind}><v>{value}</v></c>'
    rows = ['<row r="1" ht="28" customHeight="1">' + cell("A1", 9, 1, ' t="s"') + "</row>",
            '<row r="2">' + "".join(cell(f"{'ABCDE'[i]}2", i, 2, ' t="s"') for i in range(5)) + "</row>"]
    for index in range(4):
        row = index + 3
        rows.append(f'<row r="{row}">' + cell(f"A{row}", 5 + index, 0, ' t="s"')
                    + cell(f"B{row}", 1234567.891 / (index + 1), 3) + cell(f"C{row}", 0.41 / (index + 1), 4)
                    + cell(f"D{row}", 46000 + index * 31, 5) + cell(f"E{row}", (-1) ** index * 987.5, 6) + "</row>")
    rows.append('<row r="7">' + cell("A7", 10, 7, ' t="s"') + '<c r="B7" s="7"><f>SUM(B3:B6)</f><v>2572016.44</v></c></row>')
    styles = """<numFmts count="2"><numFmt numFmtId="164" formatCode="#,##0.00\\ &quot;zł&quot;"/>
<numFmt numFmtId="165" formatCode="yyyy\\-mm\\-dd"/></numFmts>
<fonts count="4"><font><sz val="11"/><color theme="1"/></font><font><b/><sz val="18"/><color theme="4"/></font>
<font><b/><sz val="11"/><color theme="0"/></font><font><b/><sz val="11"/></font></fonts>
<fills count="4"><fill><patternFill patternType="none"/></fill><fill><patternFill patternType="gray125"/></fill>
<fill><patternFill patternType="solid"><fgColor theme="4"/></patternFill></fill>
<fill><patternFill patternType="solid"><fgColor theme="4" tint="0.8"/></patternFill></fill></fills>
<cellXfs count="8"><xf/><xf fontId="1"><alignment horizontal="center" vertical="center"/></xf><xf fontId="2" fillId="2"/>
<xf numFmtId="164"/><xf numFmtId="10"/><xf numFmtId="165"/><xf numFmtId="39"/><xf fontId="3" fillId="3" numFmtId="4"/></cellXfs>"""
    return package({
        "xl/workbook.xml": f"""{XML}<workbook xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main" {SPACES}>
<sheets><sheet name="Raport" sheetId="1" r:id="rId1"/><sheet name="Notatki" sheetId="2" r:id="rId2"/></sheets></workbook>""",
        "xl/_rels/workbook.xml.rels": relations(
            ("rId1", "worksheet", "worksheets/sheet1.xml"), ("rId2", "worksheet", "worksheets/sheet2.xml"),
            ("rId3", "styles", "styles.xml"), ("rId4", "sharedStrings", "sharedStrings.xml"), ("rId5", "theme", "theme/theme1.xml")),
        "xl/theme/theme1.xml": THEME,
        "xl/styles.xml": f'{XML}<styleSheet xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main">{styles}</styleSheet>',
        "xl/sharedStrings.xml": f'{XML}<sst xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main">'
                                + "".join(f"<si><t>{word}</t></si>" for word in shared) + "</sst>",
        "xl/worksheets/sheet1.xml": f'{XML}{head}<cols><col min="1" max="1" width="18"/><col min="2" max="2" width="18"/>'
                                    '<col min="4" max="4" width="13"/></cols><sheetData>' + "".join(rows)
                                    + '</sheetData><mergeCells><mergeCell ref="A1:E1"/></mergeCells></worksheet>',
        "xl/worksheets/sheet2.xml": f'{XML}{head}<sheetData><row r="1"><c r="A1" t="inlineStr"><is><t>Drugi arkusz</t></is></c></row>'
                                    "</sheetData></worksheet>",
    })


def docx():
    def paragraph(words, style="", extra="", run=""):
        name = f'<w:pStyle w:val="{style}"/>' if style else ""
        return (f"<w:p><w:pPr>{name}{extra}</w:pPr><w:r><w:rPr>{run}</w:rPr>"
                f'<w:t xml:space="preserve">{words}</w:t></w:r></w:p>')
    item = '<w:numPr><w:ilvl w:val="{}"/><w:numId w:val="{}"/></w:numPr>'
    border = "".join(f'<w:{side} w:val="single" w:sz="4" w:color="8C8678"/>'
                     for side in ("top", "left", "bottom", "right", "insideH", "insideV"))
    table = f'<w:tbl><w:tblPr><w:tblBorders>{border}</w:tblBorders></w:tblPr><w:tblGrid><w:gridCol w:w="4500"/><w:gridCol w:w="4500"/></w:tblGrid>'
    for row in (("Etap", "Termin"), ("Projekt", "Styczeń"), ("Wdrożenie", "Marzec")):
        shade = '<w:shd w:val="clear" w:fill="EDEBFB"/>' if row[0] == "Etap" else ""
        table += "<w:tr>" + "".join(
            f'<w:tc><w:tcPr><w:tcW w:w="4500" w:type="dxa"/>{shade}</w:tcPr>{paragraph(words)}</w:tc>' for words in row) + "</w:tr>"
    table += "</w:tbl>"
    picture = ('<w:p><w:r><w:drawing><wp:inline><wp:extent cx="2438400" cy="1524000"/><wp:docPr id="1" name="p" descr="Wykres"/>'
               '<a:graphic><a:graphicData><a:blip r:embed="rId3"/></a:graphicData></a:graphic></wp:inline></w:drawing></w:r></w:p>')
    link = '<w:p><w:hyperlink r:id="rId4"><w:r><w:rPr><w:u w:val="single"/></w:rPr><w:t>Strona projektu</w:t></w:r></w:hyperlink></w:p>'
    body = (paragraph("Umowa ramowa", "Title") + paragraph("Zakres prac", "Heading1")
            + paragraph("Dokument opisuje zakres prac i terminy. ", extra='<w:jc w:val="both"/>', run="<w:b/>")
            + paragraph("Pierwszy punkt", extra=item.format(0, 1)) + paragraph("Podpunkt", extra=item.format(1, 1))
            + paragraph("Drugi punkt", extra=item.format(0, 1)) + paragraph("Kropka", extra=item.format(0, 2))
            + paragraph("Harmonogram", "Heading1") + table + picture + link
            + '<w:p><w:r><w:br w:type="page"/></w:r></w:p>' + paragraph("Druga strona", "Heading1")
            + '<w:sectPr><w:pgSz w:w="11906" w:h="16838"/><w:pgMar w:top="1440" w:right="1440" w:bottom="1440" w:left="1440"/></w:sectPr>')

    def style(key, name, paragraph_style, run_style, default=""):
        return (f'<w:style w:type="paragraph"{default} w:styleId="{key}"><w:name w:val="{name}"/>'
                f"<w:pPr>{paragraph_style}</w:pPr><w:rPr>{run_style}</w:rPr></w:style>")
    styles = ('<w:docDefaults><w:rPrDefault><w:rPr><w:rFonts w:asciiTheme="minorHAnsi"/><w:sz w:val="22"/></w:rPr></w:rPrDefault>'
              '<w:pPrDefault><w:pPr><w:spacing w:after="160" w:line="259" w:lineRule="auto"/></w:pPr></w:pPrDefault></w:docDefaults>'
              + style("Normal", "Normal", "", "", ' w:default="1"')
              + style("Title", "Title", '<w:spacing w:after="240"/>', '<w:rFonts w:asciiTheme="majorHAnsi"/><w:sz w:val="56"/>')
              + style("Heading1", "heading 1", '<w:spacing w:before="320" w:after="80"/><w:outlineLvl w:val="0"/>',
                      '<w:rFonts w:asciiTheme="majorHAnsi"/><w:color w:val="4B40D9"/><w:sz w:val="32"/>'))

    def level(index, kind, label):
        return (f'<w:lvl w:ilvl="{index}"><w:start w:val="1"/><w:numFmt w:val="{kind}"/><w:lvlText w:val="{label}"/>'
                f'<w:pPr><w:ind w:left="{720 * (index + 1)}" w:hanging="360"/></w:pPr></w:lvl>')
    numbering = ('<w:abstractNum w:abstractNumId="0">' + level(0, "decimal", "%1.") + level(1, "lowerLetter", "%2)") + "</w:abstractNum>"
                 '<w:abstractNum w:abstractNumId="1">' + level(0, "bullet", "\uf0b7") + "</w:abstractNum>"
                 '<w:num w:numId="1"><w:abstractNumId w:val="0"/></w:num><w:num w:numId="2"><w:abstractNumId w:val="1"/></w:num>')
    return package({
        "_rels/.rels": relations(("rId1", "officeDocument", "word/document.xml")),
        "word/document.xml": f"{XML}<w:document {SPACES}><w:body>{body}</w:body></w:document>",
        "word/_rels/document.xml.rels": relations(
            ("rId1", "styles", "styles.xml"), ("rId2", "numbering", "numbering.xml"), ("rId3", "image", "media/image1.png"),
            ("rId4", "hyperlink", "https://example.com/"), ("rId5", "theme", "theme/theme1.xml")),
        "word/styles.xml": f"{XML}<w:styles {SPACES}>{styles}</w:styles>",
        "word/numbering.xml": f"{XML}<w:numbering {SPACES}>{numbering}</w:numbering>",
        "word/theme/theme1.xml": THEME,
        "word/media/image1.png": png(),
    })


def pptx():
    def frame(x, y, width, height):
        return f'<a:xfrm><a:off x="{x}" y="{y}"/><a:ext cx="{width}" cy="{height}"/></a:xfrm>'

    def shape(name, place="", words=(), holder="", look="", body=""):
        lines = "".join(f"<a:p>{word}</a:p>" if word.startswith("<") else f'<a:p><a:r><a:rPr lang="pl"/><a:t>{word}</a:t></a:r></a:p>' for word in words)
        return (f'<p:sp><p:nvSpPr><p:cNvPr id="2" name="{name}"/><p:cNvSpPr/><p:nvPr>{holder}</p:nvPr></p:nvSpPr>'
                f"<p:spPr>{place}{look}</p:spPr><p:txBody><a:bodyPr {body}/><a:lstStyle/>{lines or '<a:p/>'}</p:txBody></p:sp>")

    def part(kind, content, extra="", background=""):
        return (f"{XML}<p:{kind} {SPACES}><p:cSld>{background}<p:spTree><p:nvGrpSpPr><p:cNvPr id=\"1\" name=\"\"/><p:cNvGrpSpPr/><p:nvPr/>"
                f"</p:nvGrpSpPr><p:grpSpPr/>{content}</p:spTree></p:cSld>{extra}</p:{kind}>")
    title, content = '<p:ph type="title"/>', '<p:ph idx="1"/>'
    solid = '<a:prstGeom prst="{}"><a:avLst/></a:prstGeom><a:solidFill><a:schemeClr val="{}"/></a:solidFill>'
    levels = "".join(f'<a:lvl{n}pPr marL="{342900 * n}" indent="-342900"><a:spcBef><a:spcPts val="800"/></a:spcBef><a:buChar char="•"/>'
                     f'<a:defRPr sz="{2800 - n * 300}"><a:solidFill><a:schemeClr val="tx1"/></a:solidFill><a:latin typeface="+mn-lt"/></a:defRPr></a:lvl{n}pPr>' for n in (1, 2))
    master = part("sldMaster",
                  shape("Pasek", frame(0, 0, 12192000, 180000), look=solid.format("rect", "accent1"))
                  + shape("Tytuł", frame(838200, 457200, 10515600, 1143000), ("Wzorzec",), title, body='anchor="ctr"')
                  + shape("Treść", frame(838200, 1825625, 10515600, 4351338), ("Wzorzec",), '<p:ph type="body" idx="1"/>'),
                  '<p:clrMap bg1="lt1" tx1="dk1" bg2="lt2" tx2="dk2" accent1="accent1" accent2="accent2" accent3="accent3" '
                  'accent4="accent4" accent5="accent5" accent6="accent6" hlink="hlink" folHlink="folHlink"/>'
                  '<p:txStyles><p:titleStyle><a:lvl1pPr><a:defRPr sz="4000"><a:solidFill><a:schemeClr val="accent1"/></a:solidFill>'
                  f'<a:latin typeface="+mj-lt"/></a:defRPr></a:lvl1pPr></p:titleStyle><p:bodyStyle>{levels}</p:bodyStyle><p:otherStyle/></p:txStyles>',
                  '<p:bg><p:bgRef idx="1001"><a:schemeClr val="bg1"/></p:bgRef></p:bg>')
    first = (shape("Tytuł", words=("Plan na kwartał",), holder=title)
             + shape("Treść", words=("Podgląd bez wysyłania pliku", '<a:pPr lvl="1"/><a:r><a:t>Drugi poziom</a:t></a:r>',
                                     '<a:r><a:rPr b="1"><a:solidFill><a:srgbClr val="C2410C"/></a:solidFill></a:rPr><a:t>Ważne</a:t></a:r>'), holder=content)
             + shape("Koło", frame(8600000, 4000000, 2200000, 2200000),
                     ('<a:pPr algn="ctr"/><a:r><a:rPr sz="3200" b="1"><a:solidFill><a:schemeClr val="bg1"/></a:solidFill></a:rPr><a:t>42%</a:t></a:r>',),
                     look=solid.format("ellipse", "accent2"), body='anchor="ctr"')
             + '<p:pic><p:nvPicPr><p:cNvPr id="9" name="Obraz" descr="Obraz"/><p:cNvPicPr/><p:nvPr/></p:nvPicPr><p:blipFill><a:blip r:embed="rId2"/></p:blipFill>'
             + f'<p:spPr>{frame(5200000, 4300000, 2560000, 1600000)}<a:prstGeom prst="roundRect"/></p:spPr></p:pic>')
    second = shape("Tytuł", words=("Drugi slajd",), holder=title) + shape(
        "Strzałka", frame(1200000, 2600000, 4000000, 1600000), ("Dalej",), look=solid.format("homePlate", "accent3"), body='anchor="ctr"')
    return package({
        "ppt/presentation.xml": f"""{XML}<p:presentation {SPACES}><p:sldIdLst><p:sldId id="256" r:id="rId2"/><p:sldId id="257" r:id="rId3"/></p:sldIdLst>
<p:sldSz cx="12192000" cy="6858000"/><p:defaultTextStyle/></p:presentation>""",
        "ppt/_rels/presentation.xml.rels": relations(("rId1", "slideMaster", "slideMasters/slideMaster1.xml"),
                                                     ("rId2", "slide", "slides/slide1.xml"), ("rId3", "slide", "slides/slide2.xml")),
        "ppt/slides/slide1.xml": part("sld", first), "ppt/slides/slide2.xml": part("sld", second),
        "ppt/slides/_rels/slide1.xml.rels": relations(("rId1", "slideLayout", "../slideLayouts/slideLayout1.xml"), ("rId2", "image", "../media/image1.png")),
        "ppt/slides/_rels/slide2.xml.rels": relations(("rId1", "slideLayout", "../slideLayouts/slideLayout1.xml")),
        "ppt/slideLayouts/slideLayout1.xml": part("sldLayout", shape("Tytuł", holder=title) + shape("Treść", holder=content)),
        "ppt/slideLayouts/_rels/slideLayout1.xml.rels": relations(("rId1", "slideMaster", "../slideMasters/slideMaster1.xml")),
        "ppt/slideMasters/slideMaster1.xml": master,
        "ppt/slideMasters/_rels/slideMaster1.xml.rels": relations(("rId1", "theme", "../theme/theme1.xml")),
        "ppt/theme/theme1.xml": THEME, "ppt/media/image1.png": png(),
    })


def ods():
    def row(*cells):
        return "<table:table-row>" + "".join(
            f'<table:table-cell office:value-type="{kind}"><text:p>{words}</text:p></table:table-cell>' for kind, words in cells) + "</table:table-row>"
    names = " ".join(f'xmlns:{key}="urn:oasis:names:tc:opendocument:xmlns:{key}:1.0"' for key in ("office", "table", "text"))
    return package({"content.xml": f'{XML}<office:document-content {names}><office:body><office:spreadsheet><table:table table:name="Arkusz">'
                    + row(("string", "Miasto"), ("string", "Ludność")) + row(("string", "Kraków"), ("float", "804 237"))
                    + "</table:table></office:spreadsheet></office:body></office:document-content>"})


def mp3(title="Zitter probe", artist="Zitter", seconds=2):
    """An ID3 tag with a cover in front of silence; players skip the tag."""
    def frame(name, data):
        return name + struct.pack(">I", len(data)) + b"\0\0" + data
    tag = (frame(b"TIT2", b"\x01" + title.encode("utf-16")) + frame(b"TPE1", b"\x01" + artist.encode("utf-16"))
           + frame(b"APIC", b"\0image/png\0\x03\0" + png(64, 64)))
    size = len(tag)
    head = b"ID3\x03\0\0" + bytes((size >> shift) & 127 for shift in (21, 14, 7, 0))
    # MPEG-1 Layer III, 128 kbit/s, 44.1 kHz: 417 bytes a frame, 38 frames a second.
    return head + tag + (b"\xff\xfb\x90\xc4" + bytes(413)) * (38 * seconds)



JSON = json.dumps({"name": "Zitter", "version": 13, "stable": True, "none": None, "link": "https://example.com/a",
                   "nested": {"list": [1, 2.5, "trzy"], "empty": []}}, ensure_ascii=False).replace("13", "12345678901234567890").encode()
CSV = 'Miasto;Ludność;Opis\nKraków;804237;"stolica; dawna"\nŁódź;648711;"cytat ""w środku"""\nGdańsk;487834;port\n'.encode()
MARKDOWN = """# Zitter preview

Tekst z **wyróżnieniem**, `kodem` i [linkiem](https://example.com/).

- [x] zrobione
- [ ] do zrobienia

| Kolumna | Wartość |
| --- | ---: |
| A | 1 |

```js
const answer = 42; // komentarz
```

<script>document.title = 'unsafe'</script><img src=x onerror="document.title='unsafe'" alt="obraz">
""".encode()
CODE = b'''# Fibonacci
def fib(n: int) -> int:
    """Return the n-th number."""
    return n if n < 2 else fib(n - 1) + fib(n - 2)


print("fib:", fib(10))
'''


def archive():
    return package({"docs/readme.md": MARKDOWN, "docs/data/cities.csv": CSV, "picture.png": png(), "tool.bin": bytes(64)})


FILES = {
    "data.json": ("application/json", JSON), "cities.csv": ("text/csv", CSV), "readme.md": ("text/markdown", MARKDOWN),
    "fib.py": ("text/plain", CODE),
    "report.xlsx": ("application/vnd.openxmlformats-officedocument.spreadsheetml.sheet", xlsx()),
    "contract.docx": ("application/vnd.openxmlformats-officedocument.wordprocessingml.document", docx()),
    "plan.pptx": ("application/vnd.openxmlformats-officedocument.presentationml.presentation", pptx()),
    "cities.ods": ("application/vnd.oasis.opendocument.spreadsheet", ods()),
    "files.zip": ("application/zip", archive()), "song.mp3": ("audio/mpeg", mp3()),
}
