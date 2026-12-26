# Pico 4 headset part: LHSync-pico.zip, a Magisk module with id lhsync.
# The headset's own pvrtrackingservice is not in the zip: customize.sh copies it on the headset.
cmake_minimum_required(VERSION 3.20)
project(lhsync_device_pico C)
include("${CMAKE_CURRENT_SOURCE_DIR}/../../common/device.cmake")

lhsync_device_daemon(SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/pico.c" LIBS log m)

add_library(lhsync_picotap SHARED "${CMAKE_CURRENT_SOURCE_DIR}/tap.c")
target_include_directories(lhsync_picotap PRIVATE "${LHSYNC_COMMON_DIR}")
target_link_libraries(lhsync_picotap PRIVATE ${CMAKE_DL_LIBS})
target_link_options(lhsync_picotap PRIVATE -s)

add_executable(pvrtrackingservice "${CMAKE_CURRENT_SOURCE_DIR}/wrapper.c")
target_link_options(pvrtrackingservice PRIVATE -s)

# versionCode: major * 10000 + minor * 100 + patch.
string(REPLACE "." ";" _v "${LHSYNC_VERSION}")
list(GET _v 0 _major)
list(GET _v 1 _minor)
list(GET _v 2 _patch)
math(EXPR VERSION_CODE "${_major} * 10000 + ${_minor} * 100 + ${_patch}")
set(PROP "${CMAKE_BINARY_DIR}/module.prop")
add_custom_command(
  OUTPUT "${PROP}"
  COMMAND "${Python3_EXECUTABLE}" "${LHSYNC_DEVICE_TOOL}" subst --in "${CMAKE_CURRENT_SOURCE_DIR}/module/module.prop.in"
          --out "${PROP}" "VERSION=${LHSYNC_VERSION}" "CODE=${VERSION_CODE}"
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/module/module.prop.in" "${LHSYNC_DEVICE_TOOL}" "${LHSYNC_ROOT}/VERSION"
  VERBATIM)

set(M "${CMAKE_CURRENT_SOURCE_DIR}/module")
lhsync_device_package(
  OUTPUT LHSync-pico.zip
  ENTRIES
    "t,755,META-INF/com/google/android/update-binary=${M}/META-INF/com/google/android/update-binary"
    "t,644,META-INF/com/google/android/updater-script=${M}/META-INF/com/google/android/updater-script"
    "t,755,customize.sh=${M}/customize.sh"
    "t,755,post-fs-data.sh=${M}/post-fs-data.sh"
    "t,755,service.sh=${M}/service.sh"
    "t,755,uninstall.sh=${M}/uninstall.sh"
    "t,644,module.prop=${PROP}"
    "b,755,lhsyncd=$<TARGET_FILE:lhsyncd>"
    "b,755,system/bin/pvrtrackingservice=$<TARGET_FILE:pvrtrackingservice>"
    "b,644,system/lib64/liblhsync_picotap.so=$<TARGET_FILE:lhsync_picotap>"
    "t,644,LICENSE=${LHSYNC_ROOT}/LICENSE"
  DEPENDS lhsyncd lhsync_picotap pvrtrackingservice "${PROP}")
