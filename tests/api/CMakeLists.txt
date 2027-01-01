# SPDX-License-Identifier: MIT
# API-lane tests. Requires abp_api (src/api). Run: ctest -R '^api_'
find_package(Qt6 REQUIRED COMPONENTS Test)
enable_testing()

foreach(t client models session live extras finished pending merge catalog audio_sync audio_live realtime cross_format gateway invite sigformat tokens vault probe)
    add_executable(tst_api_${t} tst_${t}.cpp)
    set_target_properties(tst_api_${t} PROPERTIES AUTOMOC ON)
    target_link_libraries(tst_api_${t} PRIVATE abp_api Qt6::Test)
    target_compile_definitions(tst_api_${t} PRIVATE
        ABP_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../fixtures")
    add_test(NAME api_${t} COMMAND tst_api_${t})
    set_tests_properties(api_${t} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()
# The gateway test verifies signatures with micro-ecc itself (an independent check of the client signing format).
target_include_directories(tst_api_probe PRIVATE ${CMAKE_SOURCE_DIR}/third_party/micro-ecc)   # fake_gateway.h
target_compile_definitions(tst_api_probe PRIVATE uECC_SUPPORTS_secp160r1=0 uECC_SUPPORTS_secp192r1=0 uECC_SUPPORTS_secp224r1=0 uECC_SUPPORTS_secp256k1=0 uECC_ASM=0 uECC_SUPPORT_COMPRESSED_POINT=0)
target_include_directories(tst_api_gateway PRIVATE ${CMAKE_SOURCE_DIR}/third_party/micro-ecc)
target_compile_definitions(tst_api_gateway PRIVATE uECC_SUPPORTS_secp160r1=0 uECC_SUPPORTS_secp192r1=0 uECC_SUPPORTS_secp224r1=0 uECC_SUPPORTS_secp256k1=0 uECC_ASM=0 uECC_SUPPORT_COMPRESSED_POINT=0)

# A live test that ran nothing because its ABP_* variables are not set shows as Skipped in ctest, not Passed.
set_tests_properties(api_live api_audio_live PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP *:[^\n]*set ABP_")
