
# RedPandaIDE #

add_executable(RedPandaIDE WIN32)
if(WIN32)
    add_custom_command(TARGET RedPandaIDE POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:rust-console-bridge> $<TARGET_FILE_DIR:RedPandaIDE>)
endif()
set_target_properties(RedPandaIDE PROPERTIES OUTPUT_NAME RedPandaRust)
target_sources(RedPandaIDE PRIVATE src/mainwindowrust.cpp)
target_sources(RedPandaIDE PRIVATE src/rustoutlinemodel.cpp src/rustoutlinemodel.h)
target_sources(RedPandaIDE PRIVATE src/rustoutlinecache.cpp src/rustoutlinecache.h)
target_sources(RedPandaIDE PRIVATE src/reformatter/rustformatter.cpp src/reformatter/rustformatter.h)
target_sources(RedPandaIDE PRIVATE src/rustcleanplan.cpp src/rustcleandialog.cpp src/rustcleandialog.h)
option(REDPANDA_UI_CHECKS "Include development UI checks in the IDE executable" OFF)
if(REDPANDA_UI_CHECKS)
    target_sources(RedPandaIDE PRIVATE src/rustuichecks.cpp)
    set_source_files_properties(src/main.cpp src/rustuichecks.cpp PROPERTIES
        COMPILE_DEFINITIONS "REDPANDA_UI_CHECKS=1;RUST_TEST_DATA_DIR=\"${CMAKE_SOURCE_DIR}/test/data\"")
    set_source_files_properties(src/sessionrecovery.cpp PROPERTIES COMPILE_DEFINITIONS REDPANDA_UI_CHECKS=1)
endif()

target_qt_plain_cpp(RedPandaIDE
    src/autolinkmanager
    src/diagnostics
    src/snippetsstorage
    src/buildartifacts
    src/diagnosticcatalog
    src/sessionstore
    src/rusttools
    src/rustprojectoptions
    src/rusttextedits
    src/rustnavigation
    src/rustprojectdialog
    src/rustlspclient
    src/rusteditorsupport
    src/rustterminal
    src/rustdebugsession
    src/rustdebugpanel
    src/rustsnippet
    src/colorscheme
    src/customfileiconprovider
    src/projectoptions
    src/settings
    src/syntaxermanager
    src/systemconsts
    src/utils
    src/visithistorymanager
    # compiler
    src/compiler/compilerinfo
    # debugger
    src/debugger/dapprotocol
    src/debugger/gdbmiresultparser
    # parser
    src/parser/cppparser
    src/parser/cpppreprocessor
    src/parser/cpptokenizer
    src/parser/parserutils
    src/parser/statementmodel
    # problems
    src/problems/competitivecompenionhandler
    src/problems/freeprojectsetformat
    src/problems/ojproblemset
    src/problems/problemcasevalidator
    # settings
    src/settings/basesettings
    src/settings/codecompletionsettings
    src/settings/codeformattersettings
    src/settings/compilersetsettings
    src/settings/compilesettings
    src/settings/debuggersettings
    src/settings/dirsettings
    src/settings/editorsettings
    src/settings/environmentsettings
    src/settings/executorsettings
    src/settings/languagesettings
    src/settings/uisettings
    # utils
    src/utils/escape
    src/utils/file
    src/utils/font
    src/utils/os
    src/utils/parsearg
    src/utils/parser
    src/utils/parsemacros
    src/utils/pe
    src/utils/terminal
    src/utils/ui
    src/utils/colorcontrast
    )

target_moc_classes(RedPandaIDE
    src/caretlist
    src/codesnippetsmanager
    src/cpprefacter
    src/editor
    src/editormanager
    src/iconsmanager
    src/main
    src/rustworkspace
    src/settingsdialog/rusttoolswidget
    src/resilientapplication
    src/sessionrecovery
    src/settingsdialog/environmentrecoverywidget
    src/project
    src/projecttemplate
    src/shortcutmanager
    src/symbolusagemanager
    src/thememanager
    src/todoparser
    src/toolsmanager
    # compiler
    src/compiler/compiler
    src/compiler/compilermanager
    src/compiler/executablerunner
    src/compiler/filecompiler
    src/compiler/nasmfilecompiler
    src/compiler/ojproblemcasesrunner
    src/compiler/projectcompiler
    src/compiler/runner
    src/compiler/stdincompiler
    # debugger
    src/debugger/dapdebugger
    src/debugger/debugger
    src/debugger/debuggermodels
    src/debugger/gdbmidebugger
    # parser
    src/parser/cppparser
    src/parser/statementmodel
    # problems
    src/problems/competitivecompenionhandler
    # reformatter
    src/reformatter/basereformatter
    src/reformatter/astyleformatter
    # settings dialog
    src/settingsdialog/settingswidget
    # widgets
    src/widgets/bookmarkmodel
    src/widgets/classbrowser
    src/widgets/codecompletionlistview
    src/widgets/codecompletionpopup
    src/widgets/coloredit
    src/widgets/compileargumentswidget
    src/widgets/customdisablediconengine
    src/widgets/customfilesystemmodel
    src/widgets/darkfusionstyle
    src/widgets/editorstabwidget
    src/widgets/filenameeditdelegate
    src/widgets/functiontooltipwidget
    src/widgets/headercompletionpopup
    src/widgets/issuestable
    src/widgets/labelwithmenu
    src/widgets/lightfusionstyle
    src/widgets/linenumbertexteditor
    src/widgets/macroinfomodel
    src/widgets/ojproblemsetmodel
    src/widgets/qconsole
    src/widgets/qpatchedcombobox
    src/widgets/searchresultview
    src/widgets/shortcutinputedit
    src/widgets/shrinkabletabwidget)

target_ui_classes(RedPandaIDE
    src/mainwindow
    # settings dialog
    src/settingsdialog/compilerautolinkwidget
    src/settingsdialog/compilergaswidget
    src/settingsdialog/compilernasmwidget
    src/settingsdialog/compilersetdirectorieswidget
    src/settingsdialog/compilersetoptionwidget
    src/settingsdialog/debuggeneralwidget
    src/settingsdialog/editorautosavewidget
    src/settingsdialog/editorclipboardwidget
    src/settingsdialog/editorcodecompletionwidget
    src/settingsdialog/editorcolorschemewidget
    src/settingsdialog/editorcustomctypekeywords
    src/settingsdialog/editorfontwidget
    src/settingsdialog/editorgeneralwidget
    src/settingsdialog/editormiscwidget
    src/settingsdialog/editorsnippetwidget
    src/settingsdialog/editorsymbolcompletionwidget
    src/settingsdialog/editorsyntaxcheckwidget
    src/settingsdialog/editortooltipswidget
    src/settingsdialog/environmentappearancewidget
    src/settingsdialog/environmentfolderswidget
    src/settingsdialog/environmentperformancewidget
    src/settingsdialog/environmentprogramswidget
    src/settingsdialog/environmentshortcutwidget
    src/settingsdialog/executorgeneralwidget
    src/settingsdialog/executorproblemsetwidget
    src/settingsdialog/formattergeneralwidget
    src/settingsdialog/formatterpathwidget
    src/settingsdialog/languageasmgenerationwidget
    src/settingsdialog/projectcompileparamaterswidget
    src/settingsdialog/projectcompilerwidget
    src/settingsdialog/projectdirectorieswidget
    src/settingsdialog/projectdllhostwidget
    src/settingsdialog/projectfileswidget
    src/settingsdialog/projectgeneralwidget
    src/settingsdialog/projectmakefilewidget
    src/settingsdialog/projectoutputwidget
    src/settingsdialog/projectprecompilewidget
    src/settingsdialog/settingsdialog
    src/settingsdialog/toolsgeneralwidget
    # widgets
    src/widgets/aboutdialog
    src/widgets/choosethemedialog
    src/widgets/cpudialog
    src/widgets/custommakefileinfodialog
    src/widgets/editorfontdialog
    src/widgets/filepropertiesdialog
    src/widgets/infomessagebox
    src/widgets/newclassdialog
    src/widgets/newheaderdialog
    src/widgets/newprojectdialog
    src/widgets/newprojectunitdialog
    src/widgets/newtemplatedialog
    src/widgets/ojproblempropertywidget
    src/widgets/projectalreadyopendialog
    src/widgets/searchdialog
    src/widgets/searchinfiledialog
    src/widgets/signalmessagedialog)

target_compile_definitions(RedPandaIDE PRIVATE
    ${GLOBAL_COMPILE_DEFINITIONS}
    APP_NAME=\"${APP_NAME}\"
    LIBEXECDIR=\"${CMAKE_INSTALL_LIBEXECDIR}\"
    REDPANDA_CPP_VERSION=\"${REDPANDA_VERSION}\"
    ARCH_X86_64=1
    ARCH_X86=1)

if(APP_VERSION_PRE_RELEASE)
    target_compile_definitions(RedPandaIDE PRIVATE
        APP_VERSION_SUFFIX=\"${APP_VERSION_PRE_RELEASE}\")
endif()

target_include_directories(RedPandaIDE PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(RedPandaIDE PRIVATE
    Qt::Core
    Qt::Concurrent
    Qt::Gui
    Qt::Network
    Qt::PrintSupport
    Qt::Svg
    Qt::Widgets
    Qt::Xml
    qsynedit
    redpanda_qt_utils)
if(REDPANDA_UI_CHECKS)
    target_link_libraries(RedPandaIDE PRIVATE Qt::Test)
endif()

#target_link_options(RedPandaIDE PRIVATE
#    $<$<CONFIG:Release>:-s -static>
#    $<$<CONFIG:MinSizeRel>:-s -static>
#)

#####################
# test-editor       #
#####################

add_executable(test-editor test/test-editor-main.cpp)

target_qt_plain_cpp(test-editor
    #settings
    src/settings/basesettings
    src/settings/dirsettings
    src/settings/editorsettings
    src/settings/codecompletionsettings

    src/parser/cppparser
    src/parser/cpppreprocessor
    src/parser/cpptokenizer
    src/parser/parserutils
    src/parser/statementmodel

    # utils
    src/utils/escape
    src/utils/file
    src/utils/font
    src/utils/os
    src/utils/parsearg
    src/utils/parsemacros
    src/utils/ui
    src/utils/colorcontrast

    src/colorscheme
    src/snippetsstorage
    src/buildartifacts
    src/diagnosticcatalog
    src/sessionstore
    src/diagnostics
    src/syntaxermanager
    src/iconsmanager
    src/systemconsts
    src/compiler/compilerinfo
    src/reformatter/basereformatter
    src/reformatter/rustformatter
    src/rusttools
    )

target_moc_classes(test-editor
    src/editor
    src/settingsdialog/settingswidget
    src/resilientapplication
    src/widgets/coloredit

    src/widgets/bookmarkmodel
    src/widgets/codecompletionlistview
    src/widgets/codecompletionpopup
    src/widgets/customdisablediconengine
    src/widgets/functiontooltipwidget
    src/widgets/headercompletionpopup

    src/symbolusagemanager
    src/codesnippetsmanager
    #test
    test/test_editor_base
    test/test_editor_symbol_completion
    test/test_settingswidget
    test/test_ide_services
    test/test_service_failure_paths
    src/widgets/searchresultview
    test/test_search_models
)
target_sources(test-editor PRIVATE defaultconfigs.qrc)
target_include_directories(test-editor PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(test-editor PRIVATE
        Qt::Core
        Qt::Gui
        Qt::PrintSupport
        Qt::Svg
        Qt::Test
        Qt::Widgets
        Qt::Xml
        qsynedit
        redpanda_qt_utils)

if (QT_FEATURE_static)
    qt_import_plugins(test-editor
        INCLUDE Qt::QOffscreenIntegrationPlugin)
endif()

add_custom_command(
    TARGET test-editor POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "$<TARGET_PROPERTY:test-editor,SOURCE_DIR>/test/resources"
        "$<TARGET_PROPERTY:test-editor,BINARY_DIR>/resources")

target_compile_definitions(test-editor PRIVATE
    ${GLOBAL_COMPILE_DEFINITIONS}
    APP_NAME=\"test-editor\"
    LIBEXECDIR=\"${CMAKE_INSTALL_LIBEXECDIR}\"
    REDPANDA_CPP_VERSION=\"${REDPANDA_VERSION}\"
    ARCH_X86_64=1
    ARCH_X86=1)

foreach(suite IN ITEMS search-models ide-services failure-paths settings smart-editing)
    add_test(NAME test-editor-${suite} COMMAND test-editor --suite ${suite})
    set_tests_properties(test-editor-${suite} PROPERTIES TIMEOUT 120 LABELS "ide;functional" ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()

add_dependencies(all-test-targets test-editor)

#####################
# test-cppparser    #
#####################

add_executable(test-cppparser test/test-cppparser-main.cpp)

target_qt_plain_cpp(test-cppparser
    src/parser/cppparser
    src/parser/cpppreprocessor
    src/parser/cpptokenizer
    src/parser/parserutils
    src/parser/statementmodel
    )

target_moc_classes(test-cppparser
    #test
    test/test_cppparser
    test/test_cpppreprocessor
    test/test_cpptokenizer
)
target_include_directories(test-cppparser PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(test-cppparser PRIVATE
        Qt::Core
        Qt::Test
        qsynedit
        redpanda_qt_utils)

if (QT_FEATURE_static)
    qt_import_plugins(test-cppparser
        INCLUDE Qt::QOffscreenIntegrationPlugin)
endif()

add_custom_command(
    TARGET test-cppparser POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "$<TARGET_PROPERTY:test-cppparser,SOURCE_DIR>/test/resources"
        "$<TARGET_PROPERTY:test-cppparser,BINARY_DIR>/resources")

target_compile_definitions(test-cppparser PRIVATE
    ${GLOBAL_COMPILE_DEFINITIONS}
    APP_NAME=\"test-cppparser\"
    LIBEXECDIR=\"${CMAKE_INSTALL_LIBEXECDIR}\"
    REDPANDA_CPP_VERSION=\"${REDPANDA_VERSION}\"
    ARCH_X86_64=1
    ARCH_X86=1)

foreach(suite IN ITEMS preprocessor tokenizer parser)
    add_test(NAME test-cppparser-${suite} COMMAND test-cppparser --suite ${suite})
    set_tests_properties(test-cppparser-${suite} PROPERTIES TIMEOUT 120 LABELS "parser;functional" ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()

add_dependencies(all-test-targets test-cppparser)

#####################
# Platform-specific #
#####################

if(WIN32)
    target_ui_classes(RedPandaIDE
        src/settingsdialog/environmentfileassociationwidget
        src/settingsdialog/projectversioninfowidget)

    target_link_libraries(RedPandaIDE PRIVATE
        advapi32
        dbghelp
        psapi
        shlwapi
        user32)
endif()

if(MACOS)
    target_link_libraries(RedPandaIDE PRIVATE Qt::GuiPrivate)
endif()

if(${FILESYSTEM_LAYOUT} STREQUAL "bundle")
    set_target_properties(RedPandaIDE PROPERTIES
        MACOSX_BUNDLE ON)
    set(MACOSX_BUNDLE_ICON_FILE RedPandaIDE.icns)
    set_source_files_properties(
        ${CMAKE_SOURCE_DIR}/platform/macos/RedPandaIDE.icns
        PROPERTIES
            MACOSX_PACKAGE_LOCATION Resources)
    target_sources(RedPandaIDE PRIVATE
        ${CMAKE_SOURCE_DIR}/platform/macos/RedPandaIDE.icns)
endif()

if(LINUX AND QT_FEATURE_static)
    qt_import_plugins(RedPandaIDE
        INCLUDE
            Qt::QComposePlatformInputContextPlugin
            Qt::QFcitx5PlatformInputContextPlugin
            Qt::QIbusPlatformInputContextPlugin)
endif()

if(${FILESYSTEM_LAYOUT} STREQUAL "hierarchy")
    install(
        TARGETS RedPandaIDE
        DESTINATION ${CMAKE_INSTALL_BINDIR})
elseif(${FILESYSTEM_LAYOUT} STREQUAL "flat")
    install(
        TARGETS RedPandaIDE
        DESTINATION .)
elseif(${FILESYSTEM_LAYOUT} STREQUAL "bundle")
    install(
        TARGETS RedPandaIDE
        BUNDLE DESTINATION .)
else()
    message(FATAL_ERROR "Unknown FILESYSTEM_LAYOUT: ${FILESYSTEM_LAYOUT}")
endif()

#########
# Paths #
#########

set (MAIN_PROGRAM_PATH_DEFS
    FILESYSTEM_LAYOUT=FILESYSTEM_LAYOUT_${FILESYSTEM_LAYOUT}
    FILESYSTEM_LAYOUT_hierarchy=1
    FILESYSTEM_LAYOUT_flat=2
    FILESYSTEM_LAYOUT_bundle=3
    MAKE_INTERFACE=MAKE_INTERFACE_${MAKE_INTERFACE}
    MAKE_INTERFACE_unix=1
    MAKE_INTERFACE_mingw32=2
    PORTABLE_CONFIG=PORTABLE_CONFIG_${PORTABLE_CONFIG}
    PORTABLE_CONFIG_oui=1
    PORTABLE_CONFIG_non=2
    PORTABLE_CONFIG_registry=3)

target_compile_definitions(RedPandaIDE PRIVATE ${MAIN_PROGRAM_PATH_DEFS})
target_compile_definitions(test-editor PRIVATE ${MAIN_PROGRAM_PATH_DEFS})

###################
# Feature options #
###################

if(LUA_ADDON)
    target_qt_plain_cpp(RedPandaIDE
        src/addon/luaapi
        src/addon/luaexecutor
        src/addon/luaruntime)

    target_compile_definitions(RedPandaIDE PRIVATE ENABLE_LUA_ADDON)

    target_link_libraries(RedPandaIDE PRIVATE lua)
endif()

if(SDCC)
    target_moc_classes(RedPandaIDE
        src/compiler/sdccfilecompiler
        src/compiler/sdccprojectcompiler)

    target_compile_definitions(RedPandaIDE PRIVATE ENABLE_SDCC)
endif()

if(VCS)
    target_qt_plain_cpp(RedPandaIDE
        src/settings/vcssettings)
    target_moc_classes(RedPandaIDE
        src/vcs/gitmanager
        src/vcs/gitrepository
        src/vcs/gitutils)

    target_ui_classes(RedPandaIDE
        src/settingsdialog/toolsgitwidget
        src/vcs/gitbranchdialog
        src/vcs/gitfetchdialog
        src/vcs/gitlogdialog
        src/vcs/gitmergedialog
        src/vcs/gitpulldialog
        src/vcs/gitpushdialog
        src/vcs/gitremotedialog
        src/vcs/gitresetdialog
        src/vcs/gituserconfigdialog)

    target_compile_definitions(RedPandaIDE PRIVATE ENABLE_VCS)
endif()

if(WINDOWS_PREFER_OPENCONSOLE)
    target_compile_definitions(RedPandaIDE PRIVATE WINDOWS_PREFER_OPENCONSOLE)
endif()

#############
# Resources #
#############

target_sources(RedPandaIDE PRIVATE
    fonts.qrc
    codes.qrc
    defaultconfigs.qrc
    icons.qrc
    projecttemplates.qrc)

# translation

target_embed_translations(RedPandaIDE
    TS_FILES
        translations/RedPandaIDE_it_IT.ts
        translations/RedPandaIDE_pt_BR.ts
        translations/RedPandaIDE_ru_RU.ts
        translations/RedPandaIDE_zh_CN.ts
        translations/RedPandaIDE_zh_TW.ts)

if(QT_FEATURE_static)
    set(qtbase_translation_filenames
        qtbase_it.qm
        qtbase_pt_BR.qm
        qtbase_ru_RU.qm
        qtbase_zh_CN.qm
        qtbase_zh_TW.qm)

    set(qtbase_translation_files)

    foreach(filename IN LISTS qtbase_translation_filenames)
        if(${QT_VERSION_MAJOR} GREATER_EQUAL 6)
            set(absolute_filename ${QT6_INSTALL_PREFIX}/${QT6_INSTALL_TRANSLATIONS}/${filename})
        else()
            # there is no `QT5_INSTALL_TRANSLATIONS`. hard-code default path
            set(absolute_filename ${QT5_INSTALL_PREFIX}/translations/${filename})
        endif()
        if(EXISTS ${absolute_filename})
            list(APPEND qtbase_translation_files ${absolute_filename})
        endif()
    endforeach()

    if(qtbase_translation_files)
        message(STATUS "Found Qt base translation files: ${qtbase_translation_files}")
        target_embed_qtbase_translations(RedPandaIDE
            QM_FILES ${qtbase_translation_files})
    else()
        message(WARNING "Qt base translation files not found")
    endif()
endif()

# appereance

file(GLOB_RECURSE resource_iconset_files
    "resources/iconsets/*.json"
    "resources/iconsets/*.svg")
target_embed_resources(RedPandaIDE
    RESOURCE_NAME iconsets
    FILES ${resource_iconset_files})

file(GLOB resource_theme_files
    "resources/themes/*.json"
    "resources/themes/*.lua"
    "resources/themes/*.png")
target_embed_resources(RedPandaIDE
    RESOURCE_NAME theme
    FILES ${resource_theme_files})

file(GLOB resource_colorscheme_files
    "resources/colorschemes/*.scheme")
target_embed_resources(RedPandaIDE
    RESOURCE_NAME colorschemes
    FILES ${resource_colorscheme_files})

# app icon

if(WIN32)
    target_sources(RedPandaIDE PRIVATE
        resources/windows_icon.rc)
elseif(MACOS)
    set(app_icon ../platform/macos/RedPandaIDE.icns)
    set_source_files_properties(${app_icon}
        PROPERTIES
            MACOSX_PACKAGE_LOCATION "Resources")
    target_sources(RedPandaIDE PRIVATE
        ${app_icon})
endif()

# Include Italian Qt standard dialogs even with a dynamically linked Qt build.
if(QT_VERSION_MAJOR GREATER_EQUAL 6 AND NOT QT_FEATURE_static)
    set(ITALIAN_QTBASE_TRANSLATION "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_TRANSLATIONS}/qtbase_it.qm")
    if(EXISTS "${ITALIAN_QTBASE_TRANSLATION}")
        target_embed_qtbase_translations(RedPandaIDE QM_FILES "${ITALIAN_QTBASE_TRANSLATION}")
    endif()
endif()

foreach(selector_case IN ITEMS missing empty unknown duplicate list-conflict)
    add_test(NAME test-runner-${selector_case}
        COMMAND ${CMAKE_COMMAND} -DCASE=${selector_case} -DTEST_PROGRAM=$<TARGET_FILE:test-editor>
            -P ${CMAKE_SOURCE_DIR}/tests/check_qtest_selector.cmake)
    set_tests_properties(test-runner-${selector_case} PROPERTIES TIMEOUT 15 LABELS "infrastructure" ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()
