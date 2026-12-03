# DOCX 排版标准核对清单

适用于 HumpWord 原生版和网页版。每项可以用来核对导入、排版和保存重开。以 Microsoft Word 桌面版作为渲染参考，分别记录 Word Windows、Word Mac 和 Word 网页版的版本与表现。清单中的条目待按样本实测。

## 1. 官方标准与适用范围

| 依据 | 对排版核对的用途 | 官方文档 |
| --- | --- | --- |
| ISO/IEC 29500-1:2016 与 ECMA-376 Part 1 | 文件结构和属性的主依据。第 17 章是 WordprocessingML，第 20 章涵盖 DrawingML，第 22 章包含共享类型与公式。 | [ISO 标准页](https://www.iso.org/standard/71691.html) · [ECMA 规范下载](https://ecma-international.org/publications-and-standards/standards/ecma-376/) |
| ECMA-376 Part 2 | OPC 封装、部件名称、内容类型和关系。用于定位正文、样式、页眉页脚、图片等部件。 | [Open Packaging Conventions](https://ecma-international.org/publications-and-standards/standards/ecma-376/) |
| ECMA-376 Part 3 | 标记兼容性与扩展，含 `mc:Ignorable`、`mc:AlternateContent` 和可用的回退内容。 | [ECMA 规范下载](https://ecma-international.org/publications-and-standards/standards/ecma-376/) · [微软标记兼容说明](https://learn.microsoft.com/en-us/office/open-xml/general/introduction-to-markup-compatibility) |
| ECMA-376 Part 4 | Transitional 的迁移功能，含旧版 VML 和历史兼容设置。普通 DOCX 与 Strict DOCX 都使用 `.docx` 后缀，核对时以包内命名空间和实际标记为准。 | [ECMA 规范下载](https://ecma-international.org/publications-and-standards/standards/ecma-376/) · [微软文件格式说明](https://learn.microsoft.com/en-us/office/compatibility/office-file-format-reference) |
| MS-OI29500 | Word 怎样解释或调整 ISO/IEC 29500 的属性，例如字体槽选择、表格边框冲突、表格宽度。 | [微软 Office 实现说明](https://learn.microsoft.com/en-us/openspecs/office_standards/ms-oi29500/) |
| MS-DOCX、MS-ODRAWXML | Word 和 Office 的扩展标记，例如兼容模式、扩展文本框、绘图和图像。 | [Word 扩展](https://learn.microsoft.com/en-us/openspecs/office_standards/ms-docx/b839fe1f-e1ca-4fa6-8c26-5954d0abbccd) · [Office 绘图扩展](https://learn.microsoft.com/en-us/openspecs/office_standards/ms-odrawxml/) |
| MS-DOC | 旧版二进制 DOC 的导入依据。另存为 DOCX 后，按本清单核对输出。 | [微软 Word 二进制文件格式](https://learn.microsoft.com/en-us/openspecs/office_file_formats/ms-doc/ccd7b486-7881-484c-a137-51170af7cc22) |

核对时同时保留**规范依据**和 **Word 实测值**。文件规范定义标记与属性语义，部分排版结果还依赖 Word 版本、兼容模式、实际字体和字形度量。同一项若出现规范与 Word 实现说明不同，记录对应条文、Word 版本和实际结果。对标准未规定的具体像素位置，以固定环境下的 Word 输出为参照。 [微软 Office 实现说明](https://learn.microsoft.com/en-us/openspecs/office_standards/ms-oi29500/) · [Word 兼容模式](https://learn.microsoft.com/en-us/openspecs/office_standards/ms-docx/90138c4d-eb18-4edc-aa6c-dfb799cb1d0d)

## 2. 逐项核对

各组标题的章节均指 ECMA-376 Part 1，另有标注的除外。`w:`、`wp:`、`a:` 等前缀用于阅读清单，解析时按命名空间 URI 识别元素。部件路径以常见位置举例，实际部件按包内关系解析。

### 文件结构、单位与兼容性

| 编号 | XML 或部件 | 可验证的结果 |
| --- | --- | --- |
| PKG-01 | `[Content_Types].xml`、`_rels/.rels`、部件对应的 `.rels` | 从根关系找到正文，分别从正文、页眉、页脚追踪资源关系。换用非默认部件名时，样式和图片仍可找到。 |
| PKG-02 | Strict 和 Transitional 命名空间、关系类型 | 用两种格式打开等价样本，比较段落、分页、表格和图片。保存后核对输出声明与实际使用的标记一致。 |
| PKG-03 | `mc:Ignorable`、`mc:ProcessContent`、`mc:AlternateContent`、`mc:Choice@Requires`、`mc:Fallback` | 按已支持的命名空间选择内容。用同一对象同时带新格式和旧预览的样本核对，页面上应只显示一次。 |
| PKG-04 | twip、半磅、EMU、百分比等属性单位 | 用已知尺寸校验转换。1 英寸等于 1,440 twip、72 pt、914,400 EMU，采用 96 CSS px/英寸时为 96 CSS px。`<w:sz w:val="22"/>` 是 11 pt，`tblW` 的 `pct=5000` 在 Word 常见的无百分号表示法下为 100%。按属性类型处理，保留小数到量测或绘制阶段。 |
| PKG-05 | `settings.xml` 中 `w:compat` 和 `w:compatSetting` | 记录 `compatibilityMode` 及实际影响用例的开关。用仅改变一个开关的样本比较行高、表宽、断行或绕排，保存后复核开关。 |
| PKG-06 | `w:sdtContent`、`w:smartTag`、`w:customXml` 等内容容器 | 在含容器的段落、表格或标题中，检查可见文字、格式和位置。复核支持编辑的子内容仍可编辑，回存时检查容器和未转换内容的保留情况。 |

依据为 ECMA-376 Part 2、Part 3、Part 4 与 §17.5、§17.15。 [ECMA 规范](https://ecma-international.org/publications-and-standards/standards/ecma-376/) · [Word 表格度量](https://learn.microsoft.com/en-us/openspecs/office_standards/ms-oi29500/d9b4a6f6-8b07-43c5-87f2-34c1238911a4) · [Word 字号单位](https://learn.microsoft.com/en-us/dotnet/api/documentformat.openxml.wordprocessing.fontsize?view=openxml-3.0.1)

### 页面、节、页眉页脚与分页（§17.6、§17.10）

| 编号 | XML 或部件 | 可验证的结果 |
| --- | --- | --- |
| PAG-01 | `w:sectPr`、`w:pgSz` | 测每节纸宽、纸高和方向。用纵向接横向的样本确认页面和版心在正确节切换。 |
| PAG-02 | `w:pgMar`、`w:pgMar@w:gutter`、`w:mirrorMargins`、`w:gutterAtTop` | 分别测四边距、装订线、奇偶页镜像与正文可用宽度。用独立的负上边距和负下边距样本记录正文与页眉页脚的相对位置。 |
| PAG-03 | `w:sectPr/w:type`、段末与正文末尾的 `w:sectPr` | 比较连续、下一页、奇数页、偶数页及分栏换节。记录节的内容范围、空白页、后续页的版心和页眉页脚。 |
| PAG-04 | `w:headerReference`、`w:footerReference`、`w:titlePg`、`w:evenAndOddHeaders` | 核对首页、奇偶页和默认页的页眉页脚。用多节样本检查显式部件、空白部件和继承上一节的区别。 |
| PAG-05 | `w:pgMar@w:top/bottom/header/footer`，页眉页脚内容 | 分别量页边到页眉页脚的距离、正文边界以及最后一行或表格到页脚的距离。短页脚、多行页脚、页眉图片三种样本均核对。 |
| PAG-06 | `w:pgNumType`、`PAGE`、`NUMPAGES`、`SECTIONPAGES` | 比较页序、文档页码、分节重启、编号格式和总页数。验证插入一页后字段更新以及保存重开后的结果。 |
| PAG-07 | `w:cols`、`w:col`、`w:br@w:type="column"` | 检查等宽与不等宽栏、栏间距、分隔线和分栏后的阅读顺序。 |
| PAG-08 | `w:br@w:type="page"`、`w:pageBreakBefore`、`w:lastRenderedPageBreak` | 比较显式分页、段前分页与上次保存的分页位置。修改纸张高度后复核重新分页，避免把缓存位置作为强制分页。 |
| PAG-09 | `w:keepNext`、`w:keepLines`、`w:widowControl` | 用页末标题、跨页正文和长度超过一页的段落检查标题随段、段内同页、孤行控制和长段继续排版。 |
| PAG-10 | `w:pgBorders`、`w:vAlign`、`w:textDirection` | 比较页边框距纸边或正文的基准、整节内容的垂直对齐，以及节级文字方向。 |

[Word 页边距实现说明](https://learn.microsoft.com/en-us/openspecs/office_standards/ms-oi29500/c13857a6-6aa5-4b53-a2a8-a8498e62085b) · [上次计算的分页位置](https://learn.microsoft.com/en-us/dotnet/api/documentformat.openxml.wordprocessing.lastrenderedpagebreak)

### 字体、段落、制表与中西文折行（§17.3、§17.7、§17.8、§17.15）

| 编号 | XML 或部件 | 可验证的结果 |
| --- | --- | --- |
| TXT-01 | `styles.xml` 的 `w:docDefaults`、`w:style`、`w:basedOn`、`w:pStyle`、`w:rStyle`、直接格式 | 同一属性在不同层设置时，列出最终生效值和来源。核对缺省、显式关闭以及样式切换。 |
| TXT-02 | `w:rFonts` 的 `ascii/hAnsi/eastAsia/cs` 和 `*Theme`、主题字体部件 | 用同一文本段内的中文、英文、数字和标点核对字体槽。比较同层主题字体与直接指定字体、跨层覆盖，以及缺字体时实际选用的字体。 |
| TXT-03 | `w:rFonts@w:hint`、`w:lang`、`w:cs`、`w:rtl` | 用弯引号、箭头、组合重音、希腊文、全角文和阿拉伯文核对 Word 的字体分派规则。含特殊字体的样本同时记录请求字体与实际字体。 |
| TXT-04 | `w:sz`、`w:szCs`、段落标记的 `w:pPr/w:rPr`、`w:b`、`w:i` | 对比不同字号和粗斜体混排、空段、末尾软回车和空单元格的基线与行高。 |
| TXT-05 | `w:spacing@w:lineRule="auto"` 和 `w:line` | 用同一模板的 10.5、11、22 pt 以及混合字号比较单倍、1.15 倍和双倍基线距。`line="276"` 相当于单行高度的 276/240，记录 Word 实际单行高度。 |
| TXT-06 | `w:spacing@w:lineRule="atLeast"/"exact"`、`w:textAlignment` | 以 twip 解释 `w:line`。用大字号或行内图验证最小值何时增高、固定值何时裁剪，以及字形在行盒内的位置。 |
| TXT-07 | `w:spacing` 的 `before/after/beforeLines/afterLines`、自动段距、`w:contextualSpacing` | 测相邻段落同样式、不同样式时的基线距。分别检查行高、段前段后合并、页首以及单元格首尾的有效段距。 |
| TXT-08 | `w:ind`、`w:jc`、`w:tabs`、`w:tab`、`w:defaultTabStop` | 比较左右与首行缩进、悬挂缩进和两端对齐。检查缺省制表位、显式左中右及小数点制表位、前导符和冲突制表位。保存重开时保留制表符。 |
| TXT-09 | `w:docGrid`、段落与文字段的 `w:snapToGrid`、`w:adjustLineHeightInTable` | 比较无网格、行网格、字符网格的每行字数和行基线。对同样的文字分别核对正文、表格、固定行距和关闭对齐网格时的结果。 |
| TXT-10 | `w:characterSpacingControl` 的 `doNotCompress`、`compressPunctuation`、`compressPunctuationAndJapaneseKana` | 同一段文字分别测试缺省和三种显式模式，记录括号、引号、逗号和日文假名的占宽与落点。缺省按关闭文档级压缩核对，行首行尾断行规则另测。保存后原字符应保留。 |
| TXT-11 | `w:kinsoku`、`w:overflowPunct`、`w:noLineBreaksBefore`、`w:noLineBreaksAfter`、`w:wordWrap` | 把全角括号、逗号、句号和长英文词放在行尾临界处，用简体、繁体、日文语言设置分别记录实际行首与行尾。 |
| TXT-12 | `w:autoSpaceDE`、`w:autoSpaceDN`、`w:w`、`w:rPr/w:spacing`、`w:kern` | 核对汉字与英文、数字的自动间距，测试 `（VLLM）`、带单位数字和引号。分别量字符缩放、字距、字偶间距后首个折行位置。 |
| TXT-13 | `w:br`、`w:cr`、`w:p`、`w:t@xml:space`、`w:noBreakHyphen`、`w:softHyphen` | 比较软回车、空段、普通空格、不换行空格和连字符。检查折行、字符数、光标和导出后结构。 |
| TXT-14 | `w:bidi`、`w:rtl`、`w:textDirection`、`w:eastAsianLayout`、`w:vertAlign`、`w:position` | 用双向文本、竖排、纵横混排、上下标核对阅读次序、字形方向与基线。比较空格、标点和数字在混排中的位置。 |

[Word 字体分派及覆盖规则](https://learn.microsoft.com/en-us/openspecs/office_standards/ms-oi29500/aef3c9a6-5d6c-434b-90b7-85e761fd8e62) · [段落行距与段距](https://learn.microsoft.com/en-us/dotnet/api/documentformat.openxml.wordprocessing.spacingbetweenlines?view=openxml-3.0.1) · [网格行距](https://learn.microsoft.com/en-us/dotnet/api/documentformat.openxml.wordprocessing.docgrid.linepitch?view=openxml-3.0.1) · [字符压缩](https://learn.microsoft.com/en-us/dotnet/api/documentformat.openxml.wordprocessing.characterspacingcontrol?view=openxml-3.0.1) · [Word 东亚断行](https://learn.microsoft.com/zh-cn/openspecs/office_standards/ms-oi29500/84486937-c3e4-4d37-8672-68892080944d)

### 表格（§17.4、§17.7.6）

| 编号 | XML 或部件 | 可验证的结果 |
| --- | --- | --- |
| TBL-01 | `w:tblW`、`w:tblGrid/w:gridCol`、`w:tcW`、`w:tblLayout`、`w:tblPrEx` | 比较 `dxa/pct/auto/nil`、固定与自动调整、列网格和首选宽度互相冲突。先测总宽和每列边界，再测有效文本宽度。用长英文词核对是否撑宽。 |
| TBL-02 | `w:jc`、`w:tblInd`、`w:gridBefore`、`w:gridAfter`、`w:wBefore`、`w:wAfter` | 对照普通流式表格的对齐、缩进和首尾缺格。分别测外边线、内容对齐线与页边距标记，由 Word 实测判断超出版心的表格如何摆放。 |
| TBL-03 | `w:tblCellMar`、`w:tcMar`、`w:tblCellSpacing`、单元格段落缩进 | 测单元格边线到首个字符的距离，以及扣除内边距后的行宽。测试表默认值、单元格覆盖、有间距和无间距。 |
| TBL-04 | `w:trHeight@w:hRule`、`w:vAlign`、`w:hideMark`、`w:textDirection` | 用空行、长内容和上下中垂直对齐核对 `auto/atLeast/exact` 的行高。另测竖排格和跨页长行内的对齐。 |
| TBL-05 | `w:gridSpan`、`w:vMerge`、Transitional 的 `w:hMerge` | 复核横向和纵向合并的格数、内容起点、边界与中间边线。检查跨页后合并关系，以及点击时光标进入对应格。 |
| TBL-06 | `w:tblBorders`、`w:tcBorders`、`w:tblPrEx`、`w:tblCellSpacing` | 核对外框、内横线、内竖线、线型与粗细。用相邻两格互相冲突、`none` 和 `nil`、不同来源覆盖、非零间距分别验证 Word 的取舍。 |
| TBL-07 | `w:tblStyle`、`w:tblLook`、`w:tblStylePr`、`w:cnfStyle`、`w:shd` | 核对首行、首列、末行、带状行列和直接格式的覆盖，比较表格填充、线条和文字格式。 |
| TBL-08 | `w:cantSplit`、`w:tblHeader`、长行内容 | 测能放入一页的禁止拆分行是否移到下一页，超过一页的行是否继续排出。核对连续表头在续页的重复及占用高度。 |
| TBL-09 | 跨页表格与 `w:pgMar`、表头重复、合并格、行拆分和边线组合 | 用三页以上样本逐页量续页顶边、底边到页眉页脚的实际间距。记录每页最后完整行或单元格的末字符，以及 Word 在整行断开和行内断开时画出的边线。 |
| TBL-10 | `w:tblpPr`、`w:tblOverlap`、正文段落锚点 | 测浮动表格相对纸张、页边距或文字位置及绕排距离。插入前文改变锚点页后，检查表格位置、边框和可编辑性。 |
| TBL-11 | `w:noWrap`、`w:tcFitText`、嵌套 `w:tbl` | 分别测试不换行、文字缩放和嵌套表格。用长词、多行、单元格内图形检查内部行宽、行高以及光标定位。 |
| TBL-12 | 编辑列边界、行高和合并格后保存 | 拖动行列边界，核对保存后的网格、宽度与高度。比较 Word 重开是否保留列位置，续页是否仍可选中并编辑同一逻辑表格。 |

[WordprocessingML 表结构](https://learn.microsoft.com/en-us/office/open-xml/word/working-with-wordprocessingml-tables) · [首选表宽](https://learn.microsoft.com/en-us/dotnet/api/documentformat.openxml.wordprocessing.tablewidth?view=openxml-3.0.1) · [Word 行级表布局例外](https://learn.microsoft.com/en-us/openspecs/office_standards/ms-oi29500/b27e9e3a-fa72-4ac0-9929-2b5971588b2b) · [Word 边框冲突](https://learn.microsoft.com/en-us/openspecs/office_standards/ms-oi29500/7c791c5d-44c3-4fe8-abdd-8f136761bb93) · [禁止跨页拆行](https://learn.microsoft.com/en-us/dotnet/api/documentformat.openxml.wordprocessing.cantsplit?view=openxml-3.0.1) · [重复表头](https://learn.microsoft.com/en-us/dotnet/api/documentformat.openxml.wordprocessing.tableheader?view=openxml-3.0.1)

### 图片、形状、文本框与公式（§17.3、§20、§22.1，另见 Part 4 和 MS-ODRAWXML）

| 编号 | XML 或部件 | 可验证的结果 |
| --- | --- | --- |
| OBJ-01 | `w:drawing/wp:inline`、`wp:extent`、`wp:effectExtent` | 比较行内图的尺寸、基线和行高。用原图像素尺寸不同、文档显示尺寸相同的样本核对物理大小。 |
| OBJ-02 | `wp:anchor`、`wp:positionH/positionV@relativeFrom`、`align/posOffset` | 分别验证相对页面、页边距、栏、行和段落的定位。移动锚点、切换节、修改页面边距，比较绝对位置与跟随行为。 |
| OBJ-03 | `wp:wrap*`、`behindDoc`、`allowOverlap`、`relativeHeight`、`layoutInCell` | 核对四周、紧密、穿越、上下和无绕排，量文字与图形间距。两图重叠、图在单元格中、图在页眉时分别检查叠放和可选中性。 |
| OBJ-04 | `a:blip@r:embed/r:link`、`a:srcRect`、`a:xfrm`、图像部件及备用图像 | 核对位图、SVG、EMF、WMF 的图像内容、透明度、裁剪、旋转和缩放。使用备用预览时确认绘图依然可定位，导出后的媒体关系完好。 |
| OBJ-05 | `wps:txbx`、`w:txbxContent`、`wps:bodyPr`、`a:prstGeom/a:custGeom` | 比较矩形与不同形状里的文本区域、内边距、垂直对齐和自动适应。复核点击可输入富文本，移动、改尺寸后文字继续排版。 |
| OBJ-06 | `w:pict`、`v:shape`、`v:imagedata`、`v:textbox`、`w:object` | 用含旧式线条、文本框、分组形状和有预览的嵌入对象的样本核对。记录预览和原始部件的保留情况。 |
| OBJ-07 | `m:oMath`、`m:oMathPara` | 核对行内与独立公式的高度、基线、分式和上下标布局，检查保存重开后的公式结构。 |

[WordprocessingML 绘图锚点](https://learn.microsoft.com/en-us/dotnet/api/documentformat.openxml.drawing.wordprocessing.anchor?view=openxml-3.0.1) · [Office 绘图扩展](https://learn.microsoft.com/en-us/openspecs/office_standards/ms-odrawxml/6aaf2ba5-6974-4560-9983-3fcd7fead7cb) · [Word VML 定位](https://learn.microsoft.com/en-us/openspecs/office_standards/ms-oi29500/edfd844d-bf1a-4109-81cd-4caa788f1449)

### 编号、目录、域与脚注（§17.9、§17.11、§17.13、§17.16）

| 编号 | XML 或部件 | 可验证的结果 |
| --- | --- | --- |
| REF-01 | `numbering.xml` 的 `w:abstractNum`、`w:num`、`w:lvl`、`w:lvlOverride`、段落 `w:numPr` | 对比多级列表、项目符号、起始号、重启、层级引用及编号后的制表。关注正文第一行和后续行的起点。 |
| REF-02 | `w:fldSimple`、`w:fldChar`、`w:instrText` 和缓存结果 | 区分字段指令、已有结果和更新后的结果。核对跨多个文字段的域、嵌套域和保存后的可更新性，避免指令占用正文宽度。 |
| REF-03 | `TOC`、`PAGEREF`、`w:outlineLvl`、目录样式、书签和制表位 | 比较已有目录与主动更新后的目录。检查标题层级、页码、引导点、缩进和长标题折行。页码改动后复核跳转目标。 |
| REF-04 | `footnotes.xml`、`endnotes.xml`、`w:footnoteReference`、`w:footnotePr`、`w:endnotePr` | 对比引用标记、分隔线、重启编号、正文有效高度，以及跨页脚注和尾注位置。 |
| REF-05 | `w:ins`、`w:del`、`w:moveFrom`、`w:moveTo`、批注范围 | 在相同修订显示模式下记录正文可见内容、边栏宽度、折行与页数。对接受和拒绝修订后的布局另做验证。 |

[微软字段交叉引用说明](https://learn.microsoft.com/en-us/openspecs/office_standards/ms-oi29500/819d2fe9-9c14-45e5-a353-21c13c2ff1f4) · [ECMA 规范](https://ecma-international.org/publications-and-standards/standards/ecma-376/)

### 保存往返与编辑一致性

| 编号 | 过程 | 可验证的结果 |
| --- | --- | --- |
| RT-01 | 打开 DOCX → 不编辑另存 → Word 重开 | 比较 XML 属性、部件关系、文本、页数及关键段表图。允许等价的 XML 写法。用 `OpenXmlValidator` 查目标格式的结构错误，并实际用 Word 打开确认没有修复提示。 |
| RT-02 | 三端都编辑同一段或同一格 | 验证插入中文、回车、合并格中输入、撤销和保存。对比本次编辑后的增量排版和同一文件重新打开后的完整排版。 |
| RT-03 | 打开 DOC → 编辑 → 另存为 DOCX → Word 重开 | 用 MS-DOC 对照导入的字体、标点设置、表宽、边框、合并与分页属性，随后检查 DOCX 的结构及排版。 |
| RT-04 | 打印布局与打印预览 | 对比相同纸张、缩放和修订显示模式下的页数、分页点、文本位置、边线及页眉页脚。记录实现是否使用打印机度量兼容选项。 |
| RT-05 | 长文档中间、末尾单元格输入与回车 | 记录增量更新前后的时间、重排页数和内容锚点。与完整重排比较最终页数、行切分和表格续页。作为项目回归项记录，性能阈值由样本和测试设备确定。 |

[微软 Open XML 校验指南](https://learn.microsoft.com/en-us/office/open-xml/word/how-to-validate-a-word-processing-document) · [Word 排版兼容选项](https://learn.microsoft.com/en-us/dotnet/api/microsoft.office.interop.word.wdcompatibility?view=word-pia)

## 3. 核对流程与记录模板

1. 固定样本及版本。记录文件 SHA-256、格式类型、兼容模式、Word 版本、HumpWord 原生构建和网页提交号、系统、浏览器、区域、实际字体、修订显示模式和视图。关闭影响比较的自动字段更新，随后再单独测更新结果。
2. 查 XML，再做单变量用例。定位部件、XPath 与属性值，追踪默认值和继承。实际文件用来重现问题，最小样本用来确认单一属性的影响。保留原文件，涉及编辑的验证使用副本。
3. 测量以纸张左上角为原点，优先记录 pt 或 mm。按顺序记录页尺寸与正文范围、表格与单元格有效宽度、采用字体及字形占宽、每行首尾文字、行基线和分页位置。截图可辅助定位，缩放比和像素密度单独记录。
4. 分别记录首次打开、编辑后、重新打开三个阶段。每处差异标明最早出现在哪个阶段，并附 Word 结果、原生结果、网页结果和 XML 或截图证据。量测误差阈值在用例里注明，文本缺失、错页和修复提示单独记为失败。

| 编号及样本 | XML 位置与生效值 | Word 参考值与版本 | 原生实测 | 网页实测 | 首个差异阶段及证据 |
| --- | --- | --- | --- | --- | --- |
| TBL-01，《项目计划书.docx》，第 1 页表格 | 待填部件、XPath、`tblW`、`tblLayout`、各列宽 | 待量外框与各列边界，单位 pt | 待测 | 待测 | 待填 |
| TXT-10，同一表格的项目概述段 | 待填 `settings.xml` 中压缩模式及生效字体 | 待量括号占宽和每行末尾 | 待测 | 待测 | 待填 |

结果填`一致`、`有差异`、`未实现`、`待测`或`不适用`。有差异时保留对照值和重现步骤，使两端能用同一个用例回归。

## 4. 首批对照样本

| 样本 | 先核对的编号 | 需要记录的量 |
| --- | --- | --- |
| 《项目计划书.docx》首页及续页 | PAG-02、PAG-05、TBL-01、TBL-03、TXT-02、TXT-10、TXT-12、TBL-09 | 纸边到表格边线的距离、每列宽、项目概述格左右内边距、首个折行差异、每页末行和续页底边距。 |
| 123.docx 与 124.docx | TXT-01、TXT-04 至 TXT-07、TXT-09、TXT-13、RT-01 | 有效字号、段落标记和软回车类型、连续基线距、网格状态、Word 重开结果。 |
| 湖北数据工程需求规格说明书 | PKG-03、PKG-06、REF-02、REF-03、OBJ-04 至 OBJ-06 | 目录页码与缩进、封面文本框坐标、逻辑图显示、预览层和原始对象是否保留。 |
| 《项目计划书(2).doc》 | RT-03、TBL-01、TBL-06、TBL-09、TXT-10 | 导入后的总宽、各列宽、边框及跨页，编辑时的定位，另存 DOCX 后在 Word 中的结果。 |
