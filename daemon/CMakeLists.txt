find_path(OPENCV_INCLUDE_DIR
  NAMES opencv2/core.hpp
  PATH_SUFFIXES opencv4
)

find_library(OPENCV_CORE_LIBRARY
  NAMES opencv_core
)

find_library(OPENCV_VIDEOIO_LIBRARY
  NAMES opencv_videoio
)

find_library(OPENCV_IMGPROC_LIBRARY
  NAMES opencv_imgproc
)

find_library(OPENCV_OBJDETECT_LIBRARY
  NAMES opencv_objdetect
)

find_library(OPENCV_DNN_LIBRARY
  NAMES opencv_dnn
)

if(NOT OPENCV_INCLUDE_DIR OR NOT OPENCV_CORE_LIBRARY OR NOT OPENCV_VIDEOIO_LIBRARY)
  message(FATAL_ERROR "OpenCV core/videoio development files not found. Install libopencv-core-dev and libopencv-videoio-dev.")
endif()

if(NOT OPENCV_IMGPROC_LIBRARY OR NOT OPENCV_OBJDETECT_LIBRARY)
  message(WARNING "OpenCV imgproc/objdetect not found. Haar detector backend will not be available.")
endif()

if(NOT OPENCV_DNN_LIBRARY)
  message(WARNING "OpenCV dnn not found. YuNet detector backend will not be available.")
endif()

find_path(SODIUM_INCLUDE_DIR sodium.h)
find_library(SODIUM_LIBRARY sodium)

if(NOT SODIUM_INCLUDE_DIR OR NOT SODIUM_LIBRARY)
  message(FATAL_ERROR "libsodium development files not found. Install libsodium-dev.")
endif()

add_library(face_unlock_crypto STATIC
  src/template_crypto.cpp
)

target_compile_options(face_unlock_crypto PRIVATE
  -Wall
  -Wextra
  -Wpedantic
)

target_include_directories(face_unlock_crypto PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/src
  ${SODIUM_INCLUDE_DIR}
)

target_link_libraries(face_unlock_crypto PUBLIC
  ${SODIUM_LIBRARY}
)

add_library(face_unlock_lockscreen_auth STATIC
  src/lockscreen_auth.cpp
)

target_compile_options(face_unlock_lockscreen_auth PRIVATE
  -Wall
  -Wextra
  -Wpedantic
)

target_include_directories(face_unlock_lockscreen_auth PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/src
)

add_executable(face-unlock-lockscreen-auth-selftest
  src/lockscreen_auth_selftest.cpp
)

target_compile_options(face-unlock-lockscreen-auth-selftest PRIVATE
  -Wall
  -Wextra
  -Wpedantic
)

target_link_libraries(face-unlock-lockscreen-auth-selftest PRIVATE
  face_unlock_lockscreen_auth
)

add_library(face_unlock_camera_lease STATIC
  src/camera_lease.cpp
)

target_compile_options(face_unlock_camera_lease PRIVATE
  -Wall
  -Wextra
  -Wpedantic
)

target_include_directories(face_unlock_camera_lease PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/src
  ${OPENCV_INCLUDE_DIR}
)

target_link_libraries(face_unlock_camera_lease PUBLIC
  ${OPENCV_CORE_LIBRARY}
  ${OPENCV_VIDEOIO_LIBRARY}
)

add_executable(face-unlock-camera-lease-selftest
  src/camera_lease_selftest.cpp
)

target_compile_options(face-unlock-camera-lease-selftest PRIVATE
  -Wall
  -Wextra
  -Wpedantic
)

target_link_libraries(face-unlock-camera-lease-selftest PRIVATE
  face_unlock_camera_lease
)

if(OPENCV_IMGPROC_LIBRARY)
  add_library(face_unlock_frame_quality STATIC
    src/frame_quality.cpp
  )
  target_compile_options(face_unlock_frame_quality PRIVATE
    -Wall
    -Wextra
    -Wpedantic
  )
  target_include_directories(face_unlock_frame_quality PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${OPENCV_INCLUDE_DIR}
  )
  target_link_libraries(face_unlock_frame_quality PUBLIC
    face_unlock_detector
    ${OPENCV_IMGPROC_LIBRARY}
  )

  add_executable(face-unlock-frame-quality-selftest
    src/frame_quality_selftest.cpp
  )
  target_compile_options(face-unlock-frame-quality-selftest PRIVATE
    -Wall
    -Wextra
    -Wpedantic
  )
  target_link_libraries(face-unlock-frame-quality-selftest PRIVATE
    face_unlock_frame_quality
  )
endif()

add_library(face_unlock_detector STATIC
  src/detector.cpp
)

target_compile_options(face_unlock_detector PRIVATE
  -Wall
  -Wextra
  -Wpedantic
)

target_include_directories(face_unlock_detector PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/src
  ${OPENCV_INCLUDE_DIR}
)

target_link_libraries(face_unlock_detector PUBLIC
  ${OPENCV_CORE_LIBRARY}
)

if(OPENCV_IMGPROC_LIBRARY AND OPENCV_OBJDETECT_LIBRARY)
  target_compile_definitions(face_unlock_detector PUBLIC FACE_UNLOCK_HAVE_OPENCV_OBJDETECT=1)
  target_link_libraries(face_unlock_detector PUBLIC
    ${OPENCV_IMGPROC_LIBRARY}
    ${OPENCV_OBJDETECT_LIBRARY}
  )
endif()

if(OPENCV_IMGPROC_LIBRARY AND OPENCV_OBJDETECT_LIBRARY AND OPENCV_DNN_LIBRARY)
  target_compile_definitions(face_unlock_detector PUBLIC FACE_UNLOCK_HAVE_OPENCV_YUNET=1)
  target_link_libraries(face_unlock_detector PUBLIC
    ${OPENCV_DNN_LIBRARY}
  )
endif()

if(OPENCV_IMGPROC_LIBRARY AND OPENCV_OBJDETECT_LIBRARY AND OPENCV_DNN_LIBRARY)
  add_library(face_unlock_recognizer STATIC src/recognizer.cpp)
  target_compile_options(face_unlock_recognizer PRIVATE
    -Wall
    -Wextra
    -Wpedantic
  )
  target_include_directories(face_unlock_recognizer PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${OPENCV_INCLUDE_DIR}
  )
  target_link_libraries(face_unlock_recognizer PUBLIC
    face_unlock_detector
    ${OPENCV_IMGPROC_LIBRARY}
    ${OPENCV_OBJDETECT_LIBRARY}
    ${OPENCV_DNN_LIBRARY}
  )

  add_executable(face-unlock-recognizer-selftest src/recognizer_selftest.cpp)
  target_compile_options(face-unlock-recognizer-selftest PRIVATE
    -Wall
    -Wextra
    -Wpedantic
  )
  target_link_libraries(face-unlock-recognizer-selftest PRIVATE
    face_unlock_recognizer
  )

  add_library(face_unlock_profile STATIC src/face_profile.cpp)
  target_compile_options(face_unlock_profile PRIVATE
    -Wall
    -Wextra
    -Wpedantic
  )
  target_include_directories(face_unlock_profile PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_link_libraries(face_unlock_profile PUBLIC
    face_unlock_recognizer
  )

  add_library(face_unlock_enrollment_session STATIC
    src/enrollment_session.cpp
  )
  target_compile_options(face_unlock_enrollment_session PRIVATE
    -Wall
    -Wextra
    -Wpedantic
  )
  target_include_directories(face_unlock_enrollment_session PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_link_libraries(face_unlock_enrollment_session PUBLIC
    face_unlock_profile
  )

  add_library(face_unlock_profile_storage STATIC
    src/profile_storage.cpp
  )
  target_compile_options(face_unlock_profile_storage PRIVATE
    -Wall
    -Wextra
    -Wpedantic
  )
  target_include_directories(face_unlock_profile_storage PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_link_libraries(face_unlock_profile_storage PUBLIC
    face_unlock_profile
    face_unlock_crypto
  )

  add_executable(face-unlock-profile-storage-selftest
    src/profile_storage_selftest.cpp
  )
  target_compile_options(face-unlock-profile-storage-selftest PRIVATE
    -Wall
    -Wextra
    -Wpedantic
  )
  target_link_libraries(face-unlock-profile-storage-selftest PRIVATE
    face_unlock_profile_storage
  )

  if(TARGET face_unlock_frame_quality)
    add_library(face_unlock_presentation_check STATIC src/presentation_check.cpp)
    target_compile_options(face_unlock_presentation_check PRIVATE -Wall -Wextra -Wpedantic)
    target_include_directories(face_unlock_presentation_check PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src ${SODIUM_INCLUDE_DIR})
    target_link_libraries(face_unlock_presentation_check PUBLIC face_unlock_detector ${OPENCV_DNN_LIBRARY} ${SODIUM_LIBRARY})
    add_executable(face-unlock-presentation-selftest src/presentation_check_selftest.cpp)
    target_compile_options(face-unlock-presentation-selftest PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    target_link_libraries(face-unlock-presentation-selftest PRIVATE face_unlock_presentation_check)
    add_executable(face-unlock-presentation-evaluate src/presentation_evaluate.cpp)
    target_compile_options(face-unlock-presentation-evaluate PRIVATE -Wall -Wextra -Wpedantic)
    target_link_libraries(face-unlock-presentation-evaluate PRIVATE
      face_unlock_presentation_check face_unlock_frame_quality face_unlock_camera_lease)
    install(TARGETS face-unlock-presentation-evaluate RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    if(BUILD_TESTING)
      add_test(NAME presentation_check COMMAND face-unlock-presentation-selftest)
      add_test(NAME presentation_evaluator_boundary COMMAND python3
        ${CMAKE_SOURCE_DIR}/scripts/test-presentation-evaluator.py $<TARGET_FILE:face-unlock-presentation-evaluate>)
      set_tests_properties(presentation_evaluator_boundary PROPERTIES TIMEOUT 15)
    endif()

    add_library(face_unlock_enrollment_controller STATIC
      src/enrollment_controller.cpp
    )
    target_compile_options(face_unlock_enrollment_controller PRIVATE
      -Wall
      -Wextra
      -Wpedantic
    )
    target_include_directories(face_unlock_enrollment_controller PUBLIC
      ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(face_unlock_enrollment_controller PUBLIC
      face_unlock_camera_lease
      face_unlock_enrollment_session
      face_unlock_frame_quality
      face_unlock_profile_storage
    )

    add_executable(face-unlock-enrollment-controller-selftest
      src/enrollment_controller_selftest.cpp
    )
    target_compile_options(face-unlock-enrollment-controller-selftest PRIVATE
      -Wall
      -Wextra
      -Wpedantic
    )
    target_link_libraries(face-unlock-enrollment-controller-selftest PRIVATE
      face_unlock_enrollment_controller
    )
  endif()

  add_executable(face-unlock-enrollment-session-selftest
    src/enrollment_session_selftest.cpp
  )
  target_compile_options(face-unlock-enrollment-session-selftest PRIVATE
    -Wall
    -Wextra
    -Wpedantic
  )
  target_link_libraries(face-unlock-enrollment-session-selftest PRIVATE
    face_unlock_enrollment_session
  )

  add_executable(face-unlock-profile-selftest
    src/face_profile_selftest.cpp
  )
  target_compile_options(face-unlock-profile-selftest PRIVATE
    -Wall
    -Wextra
    -Wpedantic
  )
  target_link_libraries(face-unlock-profile-selftest PRIVATE
    face_unlock_profile
    face_unlock_crypto
  )

  if(TARGET face_unlock_frame_quality)
    add_library(face_unlock_verification_pipeline STATIC
      src/verification_pipeline.cpp
    )
    target_compile_options(face_unlock_verification_pipeline PRIVATE
      -Wall
      -Wextra
      -Wpedantic
    )
    target_include_directories(face_unlock_verification_pipeline PUBLIC
      ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(face_unlock_verification_pipeline PUBLIC
      face_unlock_frame_quality
      face_unlock_profile
      face_unlock_presentation_check
    )

    add_executable(face-unlock-verification-pipeline-selftest
      src/verification_pipeline_selftest.cpp
    )
    target_compile_options(face-unlock-verification-pipeline-selftest PRIVATE
      -Wall
      -Wextra
      -Wpedantic
    )
    target_link_libraries(face-unlock-verification-pipeline-selftest PRIVATE
      face_unlock_verification_pipeline
    )

    add_library(face_unlock_authentication_controller STATIC
      src/authentication_controller.cpp
    )
    target_compile_options(face_unlock_authentication_controller PRIVATE
      -Wall
      -Wextra
      -Wpedantic
    )
    target_include_directories(face_unlock_authentication_controller PUBLIC
      ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(face_unlock_authentication_controller PUBLIC
      face_unlock_camera_lease
      face_unlock_profile_storage
      face_unlock_verification_pipeline
    )

    add_executable(face-unlock-authentication-controller-selftest
      src/authentication_controller_selftest.cpp
    )
    target_compile_options(face-unlock-authentication-controller-selftest PRIVATE
      -Wall
      -Wextra
      -Wpedantic
    )
    target_link_libraries(face-unlock-authentication-controller-selftest PRIVATE
      face_unlock_authentication_controller
    )

    add_executable(face-unlock-native-verification-benchmark
      src/native_verification_benchmark.cpp
    )
    target_compile_options(face-unlock-native-verification-benchmark PRIVATE
      -Wall
      -Wextra
      -Wpedantic
    )
    target_link_libraries(face-unlock-native-verification-benchmark PRIVATE
      face_unlock_verification_pipeline
      face_unlock_camera_lease
    )
  endif()
endif()

add_executable(face-unlockd
  src/main.cpp
  src/scan_status.cpp
  src/auth_session_guard.cpp
)

add_executable(face-unlock-lock-status src/scan_status_tool.cpp src/scan_status.cpp)
target_compile_options(face-unlock-lock-status PRIVATE -Wall -Wextra -Wpedantic)
install(TARGETS face-unlock-lock-status RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

target_compile_options(face-unlockd PRIVATE
  -Wall
  -Wextra
  -Wpedantic
)

target_compile_definitions(face-unlockd PRIVATE
  _GNU_SOURCE
  FACE_UNLOCK_VERSION="${FACE_UNLOCK_VERSION_LABEL}"
)

target_include_directories(face-unlockd PRIVATE
  ${OPENCV_INCLUDE_DIR}
)

target_link_libraries(face-unlockd PRIVATE
  ${OPENCV_CORE_LIBRARY}
  ${OPENCV_VIDEOIO_LIBRARY}
  face_unlock_crypto
  face_unlock_detector
  face_unlock_lockscreen_auth
  face_unlock_camera_lease
)

if(TARGET face_unlock_enrollment_controller)
  target_compile_definitions(face-unlockd PRIVATE
    FACE_UNLOCK_HAVE_NATIVE_ENROLLMENT=1
  )
  target_link_libraries(face-unlockd PRIVATE
    face_unlock_enrollment_controller
  )
endif()

if(TARGET face_unlock_authentication_controller)
  target_compile_definitions(face-unlockd PRIVATE
    FACE_UNLOCK_HAVE_NATIVE_AUTHENTICATION=1
  )
  target_link_libraries(face-unlockd PRIVATE
    face_unlock_authentication_controller
  )
endif()

if(WITH_TORCH)
  find_package(Torch REQUIRED)

  target_compile_definitions(face-unlockd PRIVATE FACE_UNLOCK_WITH_TORCH=1)

  target_link_libraries(face-unlockd PRIVATE
    ${TORCH_LIBRARIES}
  )

  set_property(TARGET face-unlockd PROPERTY CXX_STANDARD 17)
endif()

add_executable(face-unlock-crypto-selftest
  src/crypto_selftest.cpp
)

target_compile_options(face-unlock-crypto-selftest PRIVATE
  -Wall
  -Wextra
  -Wpedantic
)

target_link_libraries(face-unlock-crypto-selftest PRIVATE
  face_unlock_crypto
)

add_executable(face-unlock-template-tool
  src/template_tool.cpp
)

target_compile_options(face-unlock-template-tool PRIVATE
  -Wall
  -Wextra
  -Wpedantic
)

target_link_libraries(face-unlock-template-tool PRIVATE
  face_unlock_crypto
)

add_executable(face-unlock-key-tool
  src/key_tool.cpp
)

target_compile_options(face-unlock-key-tool PRIVATE
  -Wall
  -Wextra
  -Wpedantic
)

target_link_libraries(face-unlock-key-tool PRIVATE
  face_unlock_crypto
)


add_executable(face-unlock-detector-selftest
  src/detector_selftest.cpp
)

target_compile_options(face-unlock-detector-selftest PRIVATE
  -Wall
  -Wextra
  -Wpedantic
)

target_link_libraries(face-unlock-detector-selftest PRIVATE
  face_unlock_detector
)

if(BUILD_TESTING)
  if(TARGET face_unlock_authentication_controller)
    add_test(NAME auth_session_guard COMMAND python3 ${CMAKE_SOURCE_DIR}/scripts/test-auth-session-guard.py
      $<TARGET_FILE:face-unlockd>)
    set_tests_properties(auth_session_guard PROPERTIES TIMEOUT 15)
  endif()
  add_executable(face-unlock-scan-status-selftest src/scan_status_selftest.cpp src/scan_status.cpp)
  target_compile_options(face-unlock-scan-status-selftest PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
  add_test(NAME scan_status_publisher COMMAND face-unlock-scan-status-selftest)
  add_test(NAME scan_status_reader COMMAND python3 ${CMAKE_SOURCE_DIR}/scripts/test-lock-status.py
    $<TARGET_FILE:face-unlock-lock-status> $<TARGET_FILE:face-unlockd>)
  set_tests_properties(scan_status_reader PROPERTIES TIMEOUT 15)
  add_test(
    NAME crypto_selftest
    COMMAND face-unlock-crypto-selftest
  )

  add_test(
    NAME detector_selftest
    COMMAND face-unlock-detector-selftest
  )

  add_test(
    NAME lockscreen_auth_policy
    COMMAND face-unlock-lockscreen-auth-selftest
  )

  add_test(
    NAME camera_lease
    COMMAND face-unlock-camera-lease-selftest
  )

  if(TARGET face-unlock-frame-quality-selftest)
    add_test(
      NAME frame_quality
      COMMAND face-unlock-frame-quality-selftest
    )
  endif()

  add_test(
    NAME camera_lease_protocol
    COMMAND bash
      ${CMAKE_SOURCE_DIR}/scripts/test-camera-lease-protocol.sh
      $<TARGET_FILE:face-unlockd>
      ${CMAKE_SOURCE_DIR}/scripts/test-socket-client.sh
  )
  set_tests_properties(camera_lease_protocol PROPERTIES TIMEOUT 30)

  add_test(
    NAME enrollment_protocol
    COMMAND bash
      ${CMAKE_SOURCE_DIR}/scripts/test-enrollment-protocol.sh
      $<TARGET_FILE:face-unlockd>
      ${CMAKE_SOURCE_DIR}/scripts/test-socket-client.sh
  )
  set_tests_properties(enrollment_protocol PROPERTIES TIMEOUT 30)


  add_test(
    NAME key_template_flow
    COMMAND bash
      ${CMAKE_SOURCE_DIR}/scripts/test-key-template-flow.sh
      $<TARGET_FILE:face-unlock-key-tool>
      $<TARGET_FILE:face-unlock-template-tool>
  )

  set_tests_properties(key_template_flow PROPERTIES
    TIMEOUT 30
  )

  add_test(
    NAME daemon_metadata
    COMMAND bash
      ${CMAKE_SOURCE_DIR}/scripts/test-daemon-metadata.sh
      $<TARGET_FILE:face-unlockd>
      $<TARGET_FILE:face-unlock-key-tool>
      $<TARGET_FILE:face-unlock-template-tool>
      ${CMAKE_SOURCE_DIR}/scripts/test-socket-client.sh
  )

  set_tests_properties(daemon_metadata PROPERTIES
    TIMEOUT 30
  )

  add_test(
    NAME auth_reasons
    COMMAND bash
      ${CMAKE_SOURCE_DIR}/scripts/test-auth-reasons.sh
      $<TARGET_FILE:face-unlockd>
      $<TARGET_FILE:face-unlock-key-tool>
      $<TARGET_FILE:face-unlock-template-tool>
      ${CMAKE_SOURCE_DIR}/scripts/test-socket-client.sh
  )

  set_tests_properties(auth_reasons PROPERTIES
    TIMEOUT 30
  )

  add_test(
    NAME detector_backends
    COMMAND bash
      ${CMAKE_SOURCE_DIR}/scripts/test-detector-backends.sh
      $<TARGET_FILE:face-unlockd>
      $<TARGET_FILE:face-unlock-detector-selftest>
      ${CMAKE_SOURCE_DIR}/scripts/test-socket-client.sh
  )

  set_tests_properties(detector_backends PROPERTIES
    TIMEOUT 30
  )

  if(TARGET face-unlock-recognizer-selftest)
    add_test(NAME cpu_recognizer COMMAND bash
      ${CMAKE_SOURCE_DIR}/scripts/test-cpu-recognizer.sh
      $<TARGET_FILE:face-unlock-recognizer-selftest>
      ${CMAKE_SOURCE_DIR}/models/face_recognition_sface_2021dec.onnx)
    set_tests_properties(cpu_recognizer PROPERTIES TIMEOUT 30)
  endif()

  if(TARGET face-unlock-profile-selftest)
    add_test(
      NAME face_profile_cpp
      COMMAND $<TARGET_FILE:face-unlock-profile-selftest>
    )
    set_tests_properties(face_profile_cpp PROPERTIES TIMEOUT 30)
  endif()

  if(TARGET face-unlock-enrollment-session-selftest)
    add_test(
      NAME enrollment_session
      COMMAND $<TARGET_FILE:face-unlock-enrollment-session-selftest>
    )
  endif()

  if(TARGET face-unlock-profile-storage-selftest)
    add_test(
      NAME profile_storage
      COMMAND $<TARGET_FILE:face-unlock-profile-storage-selftest>
    )
  endif()

  if(TARGET face-unlock-enrollment-controller-selftest)
    add_test(
      NAME enrollment_controller
      COMMAND $<TARGET_FILE:face-unlock-enrollment-controller-selftest>
    )
  endif()

  if(TARGET face-unlock-verification-pipeline-selftest)
    add_test(
      NAME verification_pipeline
      COMMAND $<TARGET_FILE:face-unlock-verification-pipeline-selftest>
    )
  endif()

  if(TARGET face-unlock-authentication-controller-selftest)
    add_test(
      NAME authentication_controller
      COMMAND $<TARGET_FILE:face-unlock-authentication-controller-selftest>
    )
  endif()

  add_test(
    NAME hyprlock_dry_run
    COMMAND bash
      ${CMAKE_SOURCE_DIR}/scripts/test-hyprlock-dry-run.sh
  )

  add_test(
    NAME model_selection
    COMMAND bash
      ${CMAKE_SOURCE_DIR}/scripts/test-model-selection.sh
      ${CMAKE_SOURCE_DIR}/scripts/download-cpu-models.sh
  )

  add_test(
    NAME cpu_face_profile
    COMMAND bash
      ${CMAKE_SOURCE_DIR}/scripts/test-cpu-face-profile.sh
  )

  set_tests_properties(cpu_face_profile PROPERTIES
    TIMEOUT 30
  )
endif()

install(
  TARGETS
    face-unlockd
    face-unlock-crypto-selftest
    face-unlock-template-tool
    face-unlock-key-tool
    face-unlock-detector-selftest
    face-unlock-lockscreen-auth-selftest
    face-unlock-camera-lease-selftest
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
if(TARGET face-unlock-recognizer-selftest)
  install(
    TARGETS
      face-unlock-recognizer-selftest
      face-unlock-profile-selftest
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
  )
endif()
