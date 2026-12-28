find_path(PAM_INCLUDE_DIR security/pam_modules.h)
find_library(PAM_LIBRARY pam)

if(NOT PAM_INCLUDE_DIR OR NOT PAM_LIBRARY)
  message(FATAL_ERROR "PAM development files not found. Install libpam0g-dev.")
endif()

add_library(pam_face_unlock MODULE
  pam_face_unlock.c
)

target_compile_options(pam_face_unlock PRIVATE
  -Wall
  -Wextra
  -Wpedantic
)

target_include_directories(pam_face_unlock PRIVATE
  ${PAM_INCLUDE_DIR}
)

target_link_libraries(pam_face_unlock PRIVATE
  ${PAM_LIBRARY}
)

set_target_properties(pam_face_unlock PROPERTIES
  PREFIX ""
  OUTPUT_NAME "pam_face_unlock"
)

include(GNUInstallDirs)

if(CMAKE_LIBRARY_ARCHITECTURE)
  set(FACE_UNLOCK_PAM_MODULE_DIR
    "${CMAKE_INSTALL_LIBDIR}/${CMAKE_LIBRARY_ARCHITECTURE}/security"
  )
else()
  set(FACE_UNLOCK_PAM_MODULE_DIR "${CMAKE_INSTALL_LIBDIR}/security")
endif()

install(TARGETS pam_face_unlock
  LIBRARY DESTINATION ${FACE_UNLOCK_PAM_MODULE_DIR}
)

if(BUILD_TESTING)
  add_executable(face-unlock-pam-selftest pam_client_selftest.c)
  target_include_directories(face-unlock-pam-selftest PRIVATE ${PAM_INCLUDE_DIR})
  target_link_libraries(face-unlock-pam-selftest PRIVATE ${PAM_LIBRARY})
  target_compile_options(face-unlock-pam-selftest PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
  add_test(NAME pam_client COMMAND face-unlock-pam-selftest)
  set_tests_properties(pam_client PROPERTIES TIMEOUT 10)
endif()
