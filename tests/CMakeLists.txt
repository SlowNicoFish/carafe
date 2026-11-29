# Give every test binary its own home so QStandardPaths (including test mode)
# never points two concurrently running tests at the same library files.
function(carafe_add_test NAME)
    set(_home "${CMAKE_CURRENT_BINARY_DIR}/${NAME}-home")
    file(MAKE_DIRECTORY "${_home}")
    add_test(NAME ${NAME} COMMAND ${NAME})
    set_tests_properties(${NAME} PROPERTIES
        ENVIRONMENT "HOME=${_home};XDG_DATA_HOME=${_home}/.local/share;XDG_CONFIG_HOME=${_home}/.config;XDG_CACHE_HOME=${_home}/.cache;QT_QPA_PLATFORM=offscreen"
        WORKING_DIRECTORY "${_home}"
    )
endfunction()

qt_add_executable(carafe_storage_tests
    storage_test.cpp
    ../src/game.cpp
    ../src/storage.cpp
)

target_include_directories(carafe_storage_tests PRIVATE ../src)
target_link_libraries(carafe_storage_tests PRIVATE Qt6::Core Qt6::Test)
carafe_add_test(carafe_storage_tests)

qt_add_executable(carafe_settings_tests
    settings_test.cpp
    ../src/settings.cpp
)

target_include_directories(carafe_settings_tests PRIVATE ../src)
target_link_libraries(carafe_settings_tests PRIVATE Qt6::Core Qt6::Test)
if(TARGET KF6::Wallet)
  target_link_libraries(carafe_settings_tests PRIVATE KF6::Wallet KF6::CoreAddons)
  target_compile_definitions(carafe_settings_tests PRIVATE HAVE_KWALLET)
endif()
carafe_add_test(carafe_settings_tests)

# Same tests against the no-wallet build path, so the failure paths are not
# silently skipped when KWallet happens to be available in the environment.
qt_add_executable(carafe_settings_no_keyring_tests
    settings_test.cpp
    ../src/settings.cpp
)

target_include_directories(carafe_settings_no_keyring_tests PRIVATE ../src)
target_link_libraries(carafe_settings_no_keyring_tests PRIVATE Qt6::Core Qt6::Test)
carafe_add_test(carafe_settings_no_keyring_tests)

qt_add_executable(carafe_gamemodel_tests
    gamemodel_test.cpp
    ../src/game.cpp
    ../src/gamemodel.cpp
)

target_include_directories(carafe_gamemodel_tests PRIVATE ../src)
target_link_libraries(carafe_gamemodel_tests PRIVATE Qt6::Core Qt6::Test)
carafe_add_test(carafe_gamemodel_tests)

qt_add_executable(carafe_gamelibrary_tests
    gamelibrary_test.cpp
    ../src/game.cpp
    ../src/gamemodel.cpp
    ../src/gamelibrary.cpp
    ../src/icoextract.cpp
    ../src/storage.cpp
)

target_include_directories(carafe_gamelibrary_tests PRIVATE ../src)
target_link_libraries(carafe_gamelibrary_tests PRIVATE Qt6::Core Qt6::Concurrent Qt6::Test)
carafe_add_test(carafe_gamelibrary_tests)

qt_add_executable(carafe_launchmanager_tests
    launchmanager_test.cpp
    ../src/launchmanager.cpp
    ../src/shellargs.cpp
)

target_include_directories(carafe_launchmanager_tests PRIVATE ../src)
target_link_libraries(carafe_launchmanager_tests PRIVATE Qt6::Core Qt6::Test)
carafe_add_test(carafe_launchmanager_tests)

qt_add_executable(carafe_shellargs_tests
    shellargs_test.cpp
    ../src/shellargs.cpp
)

target_include_directories(carafe_shellargs_tests PRIVATE ../src)
target_link_libraries(carafe_shellargs_tests PRIVATE Qt6::Core Qt6::Test)
carafe_add_test(carafe_shellargs_tests)

qt_add_executable(carafe_proton_tests
    proton_test.cpp
    ../src/proton.cpp
)

target_include_directories(carafe_proton_tests PRIVATE ../src)
target_link_libraries(carafe_proton_tests PRIVATE Qt6::Core Qt6::Test)
carafe_add_test(carafe_proton_tests)

qt_add_executable(carafe_steamgrid_tests
    steamgrid_test.cpp
    ../src/steamgrid.cpp
    ../src/app_paths.h
)

target_include_directories(carafe_steamgrid_tests PRIVATE ../src)
target_link_libraries(carafe_steamgrid_tests PRIVATE Qt6::Core Qt6::Network Qt6::Test)
carafe_add_test(carafe_steamgrid_tests)

find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME carafe_release_scripts_tests
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/test_release_scripts.py)
    set_tests_properties(carafe_release_scripts_tests PROPERTIES
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
endif()
