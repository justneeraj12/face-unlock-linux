find_package(Qt6 REQUIRED COMPONENTS Widgets Network)

qt_standard_project_setup()

add_executable(face-unlock-enroll
  src/daemon_client.cpp
  src/main.cpp
  src/scanner_widget.cpp
)

target_compile_options(face-unlock-enroll PRIVATE
  -Wall
  -Wextra
  -Wpedantic
)

target_link_libraries(face-unlock-enroll PRIVATE
  Qt6::Widgets
  Qt6::Network
)

if(BUILD_TESTING)
  add_executable(face-unlock-gui-client-selftest
    src/daemon_client_selftest.cpp src/daemon_client.cpp)
  target_link_libraries(face-unlock-gui-client-selftest PRIVATE Qt6::Network)
  target_compile_options(face-unlock-gui-client-selftest PRIVATE
    -Wall -Wextra -Wpedantic -UNDEBUG)
  add_test(NAME gui_async_client COMMAND face-unlock-gui-client-selftest)
  set_tests_properties(gui_async_client PROPERTIES TIMEOUT 10)
  add_test(
    NAME gui_enrollment_json
    COMMAND $<TARGET_FILE:face-unlock-enroll>
      --self-test-enrollment-json
  )
  add_test(
    NAME gui_scanner_widget
    COMMAND $<TARGET_FILE:face-unlock-enroll>
      --self-test-scanner
  )
  set_tests_properties(gui_scanner_widget PROPERTIES
    ENVIRONMENT
      "QT_QPA_PLATFORM=offscreen;QT_QPA_PLATFORMTHEME=;QT_STYLE_OVERRIDE=Fusion"
  )
endif()

install(TARGETS face-unlock-enroll
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
