# The MODUQUAD audio engine. Plain C++17, no JUCE, no plugin code.
# Later plugins can reuse this folder (the four cores, Radiate, the QPAS-style resonance, Smile Pass, !!¡¡).

add_library(moduquad_engine STATIC
    src/Engine.cpp
    src/Resampling.cpp
)

target_include_directories(moduquad_engine PUBLIC include)
target_compile_features(moduquad_engine PUBLIC cxx_std_17)

if(MODUQUAD_BUILD_TESTS)
    # The test also builds a frozen copy of the 0.1.1 engine (namespace mq011) to prove that sounds with every
    # modulation Off are unchanged.
    add_executable(moduquad_engine_test tests/engine_test.cpp tests/frozen_0_1_1/Engine.cpp tests/frozen_0_1_1/Resampling.cpp)
    target_link_libraries(moduquad_engine_test PRIVATE moduquad_engine)
    add_test(NAME engine COMMAND moduquad_engine_test)
endif()
