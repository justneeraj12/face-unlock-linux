cmake_minimum_required(VERSION 3.22)

project(face-unlock-linux
  VERSION 0.2.0
  DESCRIPTION "Experimental face unlock utility for Ubuntu Linux"
  LANGUAGES C CXX
)

set(FACE_UNLOCK_VERSION_LABEL "0.2.0-beta.2")
set(FACE_UNLOCK_DEBIAN_VERSION "0.2.0~beta2")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(GNUInstallDirs)
include(CTest)

if(BUILD_TESTING)
  add_test(NAME setup_config COMMAND python3 ${CMAKE_SOURCE_DIR}/scripts/test-setup.py)
  set_tests_properties(setup_config PROPERTIES TIMEOUT 15)
  add_test(NAME user_service_sandbox COMMAND python3 ${CMAKE_SOURCE_DIR}/scripts/test-user-service.py
    ${CMAKE_SOURCE_DIR}/packaging/systemd/face-unlockd.service)
  set_tests_properties(user_service_sandbox PROPERTIES TIMEOUT 25 SKIP_RETURN_CODE 77)
endif()

option(WITH_TORCH "Build daemon with optional LibTorch/TorchScript support" OFF)
option(BUILD_GUI "Build optional Qt enrollment GUI" OFF)

add_subdirectory(daemon)
add_subdirectory(pam)

if(BUILD_GUI)
  add_subdirectory(gui)
endif()

install(FILES
  README.md
  SECURITY.md
  CONTRIBUTING.md
  ROADMAP.md
  DESTINATION ${CMAKE_INSTALL_DOCDIR}
)

install(DIRECTORY
  docs/
  DESTINATION ${CMAKE_INSTALL_DOCDIR}/docs
  FILES_MATCHING PATTERN "*.md"
  PATTERN "*.png"
  PATTERN "*.svg"
)

install(FILES
  packaging/desktop/face-unlock-enroll.desktop
  DESTINATION ${CMAKE_INSTALL_DATADIR}/applications
)

install(FILES
  packaging/icons/face-unlock-linux.svg
  DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps
)

install(DIRECTORY
  scripts/
  DESTINATION ${CMAKE_INSTALL_DATADIR}/face-unlock-linux/scripts
  FILE_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE
  FILES_MATCHING
  PATTERN "*.sh"
  PATTERN "*.py"
  PATTERN "__pycache__" EXCLUDE
)

install(PROGRAMS
  scripts/face-unlock-setup.sh
  DESTINATION ${CMAKE_INSTALL_BINDIR}
  RENAME face-unlock-setup
)

install(PROGRAMS scripts/face-unlock-doctor.py
  DESTINATION ${CMAKE_INSTALL_BINDIR}
  RENAME face-unlock-doctor)

install(FILES packaging/hyprlock/face-unlock-status.conf
  DESTINATION ${CMAKE_INSTALL_DATADIR}/face-unlock-linux/hyprlock)

install(DIRECTORY
  packaging/systemd/
  DESTINATION ${CMAKE_INSTALL_DATADIR}/face-unlock-linux/systemd
  FILES_MATCHING PATTERN "*.service"
)

set(CPACK_PACKAGE_NAME "face-unlock-linux")
set(CPACK_PACKAGE_VENDOR "face-unlock-linux contributors")
set(CPACK_PACKAGE_CONTACT "https://github.com/justneeraj12/face-unlock-linux")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Experimental face unlock daemon and PAM bridge for Ubuntu Linux")
set(CPACK_PACKAGE_VERSION ${FACE_UNLOCK_DEBIAN_VERSION})
set(CPACK_DEBIAN_PACKAGE_VERSION ${FACE_UNLOCK_DEBIAN_VERSION})
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/justneeraj12/face-unlock-linux")

set(CPACK_GENERATOR "DEB")
set(CPACK_DEBIAN_PACKAGE_MAINTAINER "face-unlock-linux contributors")
set(CPACK_DEBIAN_PACKAGE_SECTION "utils")
set(CPACK_DEBIAN_PACKAGE_PRIORITY "optional")
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)

# Resolve exact runtime ABI packages from the binaries built on each Ubuntu
# release. Hard-coding OpenCV SONAME package names breaks cross-LTS packages.
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_PACKAGE_DEPENDS "ca-certificates, curl, python3, systemd, dbus-user-session")

set(CPACK_DEBIAN_PACKAGE_DESCRIPTION
"Experimental face unlock daemon and minimal PAM IPC bridge.

This package installs application files and documentation only.

It does not automatically modify PAM configuration, sudo, login managers,
lock-screen configuration, GDM, SDDM, LightDM, or common-auth."
)

include(CPack)
