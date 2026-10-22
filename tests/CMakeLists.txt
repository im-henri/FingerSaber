cmake_minimum_required(VERSION 3.21)
project(FingerSaberOpenXRTests LANGUAGES CXX)
enable_testing()
add_executable(fingersaber-openxr-tests
    openxr-backend.cpp
    ../src/OpenXRHandTracking.cpp
    ../src/OpenXRHandInteraction.cpp)
target_include_directories(fingersaber-openxr-tests PRIVATE ../include)
target_compile_features(fingersaber-openxr-tests PRIVATE cxx_std_20)
add_test(NAME openxr-backend COMMAND fingersaber-openxr-tests)
