# The MODUQUAD audio engine. Plain C++17, no JUCE, no plugin code.
# Later plugins can reuse this folder (the four cores, Radiate, the QPAS-style resonance, Smile Pass, !!¡¡).

add_library(moduquad_engine STATIC
    src/Engine.cpp
    src/Resampling.cpp
)

target_include_directories(moduquad_engine PUBLIC include)
target_compile_features(moduquad_engine PUBLIC cxx_std_17)

if(MODUQUAD_BUILD_TESTS)
    add_executable(moduquad_engine_test tests/engine_test.cpp)
    target_link_libraries(moduquad_engine_test PRIVATE moduquad_engine)
    add_test(NAME engine COMMAND moduquad_engine_test)
endif()
