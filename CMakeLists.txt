cmake_minimum_required(VERSION 3.21)
project(HumpWord VERSION 0.2.0 LANGUAGES CXX)

find_package(Qt6 6.5 REQUIRED COMPONENTS Concurrent Gui PrintSupport Widgets Xml)
find_package(LibArchive QUIET)
find_package(ZLIB REQUIRED)

set(QT_I18N_SOURCE_LANGUAGE zh-Hans)
qt_standard_project_setup()

add_library(humpk_word_core STATIC
    src/editor/qt/DocumentAdapter.cpp
    src/editor/qt/PictureObject.cpp
    src/editor/selection/EditorSelection.cpp
    src/editor/table/TableEditor.cpp
    src/editor/table/TableStructure.cpp
    src/layout/DocumentLayout.cpp
    src/layout/drawing/PictureGeometry.cpp
    src/layout/drawing/ShapeGeometry.cpp
    src/layout/drawing/ShapeTextLayout.cpp
    src/layout/anchor/AnchorFlow.cpp
    src/layout/anchor/AnchorLayout.cpp
    src/layout/anchor/DocumentPictureLayout.cpp
    src/layout/page/PageBandLayout.cpp
    src/layout/page/PageParagraphLayout.cpp
    src/model/inline/WordStream.cpp
    src/model/inline/DrawingImage.cpp
    src/model/graphic/Shape.cpp
    src/model/review/DocumentStatistics.cpp
    src/model/reference/References.cpp
    src/layout/page/PagePainting.cpp
    src/layout/table/DocumentTableLayout.cpp
    src/layout/table/PageCellLayout.cpp
    src/layout/table/TableLayout.cpp
    src/layout/table/TableResizeLayout.cpp
    src/layout/text/LayoutPositions.cpp
    src/layout/text/InlineTypography.cpp
    src/layout/text/ListLayout.cpp
    src/model/style/GalleryStyles.cpp
    src/model/style/Numbering.cpp
    src/layout/text/ParagraphProjection.cpp
    src/layout/text/WordFont.cpp
    src/layout/text/SectionLayout.cpp
    src/model/document/PageSection.cpp
    src/io/doc/CompoundFile.cpp
    src/io/doc/BinaryWord.cpp
    src/io/doc/DocFormatting.cpp
    src/io/doc/DocTable.cpp
    src/io/doc/DocPictures.cpp
    src/io/doc/DocImport.cpp
    src/io/docx/DocxFile.cpp
    src/io/docx/DocxParagraph.cpp
    src/io/docx/reference/DocxReferences.cpp
    src/io/docx/DocxSourceIndex.cpp
    src/io/docx/DocxXml.cpp
    src/io/docx/drawing/DocxPicture.cpp
    src/io/docx/drawing/MetafilePreview.cpp
    src/io/docx/drawing/EmfPlusRaster.cpp
    src/io/docx/drawing/PictureAppearanceXml.cpp
    src/io/docx/drawing/DocxShape.cpp
    src/io/docx/drawing/AnchorXml.cpp
    src/io/docx/table/TableReader.cpp
    src/io/docx/table/TableGrid.cpp
    src/io/docx/table/TableWriter.cpp
    src/io/docx/table/TableMetricsXml.cpp
    src/io/zip/ZipPackage.cpp
)
target_compile_features(humpk_word_core PUBLIC cxx_std_20)
target_include_directories(humpk_word_core PUBLIC src)
target_link_libraries(humpk_word_core PUBLIC Qt6::Gui PRIVATE Qt6::Xml ZLIB::ZLIB)

add_library(humpk_word_widgets STATIC
    src/editor/Editor.cpp
    src/editor/PagedEditor.cpp
    src/editor/view/EditorView.cpp
    src/editor/format/HomeFormatting.cpp
    src/editor/format/HomeSort.cpp
    src/editor/format/HyperlinkEditing.cpp
    src/editor/review/CommentEditing.cpp
    src/editor/review/RevisionEditing.cpp
    src/editor/reference/ReferenceEditing.cpp
    src/editor/reference/ReferenceLists.cpp
    src/editor/page/PageInsertion.cpp
    src/editor/table/TableBorders.cpp
    src/editor/table/TableLayoutCommands.cpp
    src/editor/table/TableResize.cpp
    src/editor/selection/EditorClipboard.cpp
    src/editor/selection/TextRegionEditing.cpp
    src/editor/drawing/PictureEditing.cpp
    src/editor/drawing/PictureFormatting.cpp
    src/editor/drawing/PictureArrangement.cpp
    src/editor/drawing/DrawingSelection.cpp
    src/editor/drawing/PictureHandles.cpp
    src/editor/drawing/PictureMove.cpp
    src/editor/drawing/ShapeEditing.cpp
    src/editor/drawing/TextBoxEditing.cpp
    src/editor/drawing/ShapeTextEditor.cpp
    src/editor/drawing/ShapeDrawing.cpp
    src/ui/window/MainWindow.cpp
    src/ui/print/DocumentPrinting.cpp
    src/ui/print/PrintPreview.cpp
    src/ui/view/DocumentRulers.cpp
    src/ui/view/NavigationPane.cpp
    src/ui/review/ReviewPane.cpp
    src/ui/review/ReviewCommands.cpp
    src/ui/reference/ReferenceCommands.cpp
    src/ui/contextmenu/ContextMenuAppearance.cpp
    src/ui/contextmenu/EditorContextMenu.cpp
    src/ui/statusbar/DocumentStatusBar.cpp
    src/ui/find/FindBar.cpp
    src/ui/drawing/PicturePositionDialog.cpp
    src/ui/drawing/PictureSizeDialog.cpp
    src/ui/drawing/PictureMenus.cpp
    src/ui/drawing/ShapeMenus.cpp
    src/ui/drawing/SelectionPane.cpp
    src/ui/ribbon/FontFamilyNames.cpp
    src/ui/ribbon/HomeCommands.cpp
    src/ui/ribbon/CoverMenu.cpp
    src/ui/ribbon/HomeListMenus.cpp
    src/ui/ribbon/Ribbon.cpp
    src/ui/ribbon/RibbonGallery.cpp
    src/ui/ribbon/RibbonColors.cpp
    src/ui/ribbon/RibbonScrollArea.cpp
    src/ui/ribbon/TypographyMenus.cpp
    src/ui/ribbon/TableGrid.cpp
    src/ui/ribbon/TableRibbon.cpp
)
target_link_libraries(humpk_word_widgets PUBLIC humpk_word_core Qt6::Widgets PRIVATE Qt6::Concurrent Qt6::PrintSupport)

qt_add_executable(HumpWord WIN32 MACOSX_BUNDLE src/main.cpp)
target_compile_definitions(HumpWord PRIVATE HUMPWORD_VERSION="${PROJECT_VERSION}")
qt_add_resources(HumpWord app_brand
    PREFIX "/app"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/resources/app"
    FILES resources/app/HumpWord.png
)
file(GLOB ribbon_icons CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/resources/ribbon/*.png")
qt_add_resources(HumpWord ribbon_icons
    PREFIX "/ribbon"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/resources/ribbon"
    FILES ${ribbon_icons} resources/ribbon/LICENSE
)
target_link_libraries(HumpWord PRIVATE humpk_word_widgets)
set_target_properties(HumpWord PROPERTIES
    MACOSX_BUNDLE_BUNDLE_NAME "HumpWord"
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.humpk.office.word"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
)
if(APPLE)
    set_source_files_properties(resources/app/HumpWord.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    target_sources(HumpWord PRIVATE resources/app/HumpWord.icns)
    set_target_properties(HumpWord PROPERTIES
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/resources/macos/Info.plist.in"
        MACOSX_BUNDLE_ICON_FILE "HumpWord.icns"
    )
elseif(WIN32)
    enable_language(RC)
    configure_file(resources/app/HumpWord.rc.in HumpWord.rc @ONLY)
    set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/HumpWord.rc" PROPERTIES
        OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/resources/app/HumpWord.ico"
    )
    target_sources(HumpWord PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/HumpWord.rc")
endif()

if(LibArchive_FOUND)
    target_link_libraries(humpk_word_core PRIVATE LibArchive::LibArchive)
elseif(APPLE)
    # The SDK provides the library, but some installations omit its public headers.
    find_library(APPLE_LIBARCHIVE archive REQUIRED)
    target_link_libraries(humpk_word_core PRIVATE "${APPLE_LIBARCHIVE}")
    target_compile_definitions(humpk_word_core PRIVATE WORD_USE_APPLE_LIBARCHIVE)
else()
    message(FATAL_ERROR "Install the libarchive development package to build HumpWord.")
endif()

option(BUILD_TESTING "Build HumpWord regression tests" OFF)
include(CTest)
if(BUILD_TESTING)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Test)
    qt_add_executable(document_layout_tests tests/DocumentLayoutTests.cpp)
    target_link_libraries(document_layout_tests PRIVATE humpk_word_core Qt6::Test)
    add_test(NAME document_layout_tests COMMAND document_layout_tests)

    qt_add_executable(word_regression_tests tests/WordRegressionTests.cpp)
    target_link_libraries(word_regression_tests PRIVATE humpk_word_widgets Qt6::PrintSupport Qt6::Test Qt6::Xml)
    add_test(NAME word_regression_tests COMMAND word_regression_tests)
    set_tests_properties(document_layout_tests word_regression_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
