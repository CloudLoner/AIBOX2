#pragma once
#include <string>
#include "serial_link.h"

/* 扫描 dir 目录内符合标准命名（coding_1..8 / idle_1..8 / hot_1..8 / ai_1..8 / offwork_1..8 / happy_1..8 / dizzy_1..8，
 * 支持可选两位数字前缀如 00_coding_1.png，支持 png/jpg/bmp）的图片，
 * 用 Windows 原生 GDI+ 等比缩放到 136x108 白底 RGB565，通过串口流式导入 AIBOX PSRAM。
 * 返回成功导入的槽位数量。 */
int import_pet_pack_dir(SerialLink& link, const std::string& dir);
