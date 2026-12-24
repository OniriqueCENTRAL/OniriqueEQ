cmake_minimum_required(VERSION 3.22)

# Mac : binaire universel (Intel + Apple Silicon), à définir avant project()
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "")

project(OniriqueEQ VERSION 0.1.0 LANGUAGES C CXX)

# Windows : le runtime C++ À L'INTÉRIEUR du plugin (/MT). Sinon le plugin utilise le MSVCP140.dll déjà chargé par le
# DAW ; s'il est plus ancien que le compilateur (Cubase), le plugin plante au scan et finit sur la liste de blocage.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        9.0.7
    GIT_SHALLOW    ON)
FetchContent_MakeAvailable(JUCE)

# AU (Logic, GarageBand) uniquement sur Mac
# AAX (Pro Tools) mis de côté pour l'instant : seulement si on le demande (cmake -DONIRIQUE_AAX=ON)
option(ONIRIQUE_AAX "Compiler aussi le format AAX" OFF)
set(ONIRIQUE_FORMATS VST3 Standalone)
if(ONIRIQUE_AAX)
    list(APPEND ONIRIQUE_FORMATS AAX)
endif()
if(APPLE)
    list(APPEND ONIRIQUE_FORMATS AU)
endif()

# AAX (Pro Tools) : SDK Avid téléchargé sur developer.avid.com. Sans lui, JUCE prend le SDK AAX qu'il embarque.
set(ONIRIQUE_AAX_SDK "E:/DEV/aax-sdk-2-8-0" CACHE PATH "Dossier du SDK AAX d'Avid")
if(EXISTS "${ONIRIQUE_AAX_SDK}/Interfaces")
    juce_set_aax_sdk_path("${ONIRIQUE_AAX_SDK}")
endif()

juce_add_plugin(OniriqueEQ
    COMPANY_NAME                Onirique
    PLUGIN_MANUFACTURER_CODE    Onir
    PLUGIN_CODE                 Oneq
    FORMATS                     ${ONIRIQUE_FORMATS}
    AU_MAIN_TYPE                kAudioUnitType_Effect
    PRODUCT_NAME                "ONIRIQUE EQ"
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    VST3_CATEGORIES             Fx
    AAX_IDENTIFIER              store.onirique.eq
    AAX_CATEGORY                AAX_ePlugInCategory_EQ
    COPY_PLUGIN_AFTER_BUILD     FALSE)

target_sources(OniriqueEQ PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/ui/Css.cpp
    Source/ui/Credits.cpp
    Source/ui/View.cpp
    Source/ui/Panels.cpp
    Source/ui/Menus.cpp
    Source/ui/Glass.cpp)

# les caractères de l'interface (Inter), intégrés au binaire
juce_add_binary_data(OniriqueAssets SOURCES Resources/Fonts/Inter-Medium.ttf Resources/Fonts/Inter-SemiBold.ttf Resources/Fonts/Inter-Bold.ttf Resources/Fonts/Inter-ExtraBold.ttf)

target_include_directories(OniriqueEQ PRIVATE Source)

# Licence ONIRIQUE : vérification du fichier écrit par ONIRIQUE CENTRAL, pastille et page d'activation.
include(License/OniriqueLicense.cmake)
onirique_add_license(OniriqueEQ)

target_compile_definitions(OniriqueEQ PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

# Mac : sans cette option, Core Graphics fusionne toutes les petites zones animées (étoiles, logo, mètres,
# analyseur) en une seule grande zone et redessine presque toute la fenêtre à chaque image. Avec elle, JUCE
# passe par un rendu Metal qui ne redessine que les zones demandées.
if(APPLE)
    target_compile_definitions(OniriqueEQ PUBLIC JUCE_COREGRAPHICS_RENDER_WITH_MULTIPLE_PAINT_CALLS=1)
endif()

target_link_libraries(OniriqueEQ
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
        OniriqueAssets
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Banc d'essai du moteur (hors du plugin) : cmake -DONIRIQUE_TESTS=ON
option(ONIRIQUE_TESTS "Compiler le banc d'essai EqBench" OFF)
if(ONIRIQUE_TESTS)
    juce_add_console_app(EqBench PRODUCT_NAME "EqBench")
    target_sources(EqBench PRIVATE Tests/EqBench.cpp)
    target_include_directories(EqBench PRIVATE Source)
    target_compile_definitions(EqBench PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    if(MSVC)
        target_compile_options(EqBench PRIVATE /utf-8)
    endif()
    target_link_libraries(EqBench PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)

    # le nouveau moteur : chaque mode mesuré
    juce_add_console_app(EngineBench PRODUCT_NAME "EngineBench")
    target_sources(EngineBench PRIVATE Tests/EngineBench.cpp)
    target_include_directories(EngineBench PRIVATE Source)
    target_compile_definitions(EngineBench PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    if(MSVC)
        target_compile_options(EngineBench PRIVATE /utf-8 $<$<CONFIG:Release>:/O2>)
    endif()
    target_link_libraries(EngineBench PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)

    # l'hôte d'essai : charge deux versions du vrai .vst3 et compare leur son
    juce_add_console_app(EqHost PRODUCT_NAME "EqHost")
    target_sources(EqHost PRIVATE Tests/EqHost.cpp)
    target_compile_definitions(EqHost PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_PLUGINHOST_VST3=1 JUCE_MODAL_LOOPS_PERMITTED=1)
    if(MSVC)
        target_compile_options(EqHost PRIVATE /utf-8)
    endif()
    target_link_libraries(EqHost PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)

    # photographie la vraie fenêtre pendant que de la musique joue
    juce_add_console_app(EqShots PRODUCT_NAME "EqShots")
    target_sources(EqShots PRIVATE Tests/EqShots.cpp)
    target_include_directories(EqShots PRIVATE Source $<TARGET_PROPERTY:OniriqueEQ,INCLUDE_DIRECTORIES>)
    target_compile_definitions(EqShots PRIVATE $<TARGET_PROPERTY:OniriqueEQ,COMPILE_DEFINITIONS>)
    set_target_properties(EqShots PROPERTIES CXX_STANDARD 17)
    if(MSVC)
        target_compile_options(EqShots PRIVATE /utf-8)
    endif()
    target_link_libraries(EqShots PRIVATE OniriqueEQ)

    # chaque preset d'usine, mesuré dans le vrai plugin
    juce_add_console_app(PresetBench PRODUCT_NAME "PresetBench")
    target_sources(PresetBench PRIVATE Tests/PresetBench.cpp)
    target_include_directories(PresetBench PRIVATE Source $<TARGET_PROPERTY:OniriqueEQ,INCLUDE_DIRECTORIES>)
    target_compile_definitions(PresetBench PRIVATE $<TARGET_PROPERTY:OniriqueEQ,COMPILE_DEFINITIONS>)
    set_target_properties(PresetBench PROPERTIES CXX_STANDARD 17)
    if(MSVC)
        target_compile_options(PresetBench PRIVATE /utf-8)
    endif()
    target_link_libraries(PresetBench PRIVATE OniriqueEQ)
endif()
