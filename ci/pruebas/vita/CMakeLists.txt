# Autoprueba de PS Vita para retroGame, hecha con vitasdk y vita2d (los dos libres).
cmake_minimum_required(VERSION 3.16)
if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "")
endif()
project(rgvita C)
include("${VITASDK}/share/vita.cmake" REQUIRED)
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -O2 -Wall -std=gnu11 -mfpu=neon")
add_executable(rgvita main.c)
target_link_libraries(rgvita vita2d m
  SceDisplay_stub SceGxm_stub SceSysmodule_stub SceCtrl_stub SceTouch_stub SceAudio_stub
  SceCommonDialog_stub SceAppMgr_stub ScePgf_stub ScePvf_stub SceLibKernel_stub freetype png jpeg z)
vita_create_self(eboot.bin rgvita)
vita_create_vpk(Prueba-PSVita.vpk RGVT00001 eboot.bin VERSION 01.00 NAME "Prueba PS Vita")
