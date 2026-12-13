@echo off
REM AIBOX 三大类联动通知脚本 (card 文字弹窗 / flash 闪烁通知 / anim 动画通知)
REM 用法:
REM   notify.bat <state> <app> [title] [sub] [style] [color] [anim] [dur] [sticky]
REM 说明:
REM   sticky=1（或 dur=-1）表示【必须手动按设备任意键取消】，不会自动超时消失！
REM 示例:
REM   notify.bat done  Build  "编译完成"     "耗时 12s"         card  green
REM   notify.bat error PROD   "紧急闪烁提醒" "请立即查看电脑"   flash red   ""    0  1
REM   notify.bat done  Pet    "动画通知到达" "播放专属动图提醒" anim  pink  happy -1
setlocal
set "ST=%~1"
set "AP=%~2"
set "TT=%~3"
set "SB=%~4"
set "SY=%~5"
set "CL=%~6"
set "AN=%~7"
set "DR=%~8"
set "SK=%~9"
if "%ST%"=="" set "ST=done"
if "%AP%"=="" set "AP=Task"
if "%SY%"=="" set "SY=card"
if "%DR%"=="" set "DR=0"
if "%SK%"=="" set "SK=0"
curl.exe -s -m 2 -X POST "http://127.0.0.1:18080/notify" ^
  -H "Content-Type: application/json" ^
  -d "{\"state\":\"%ST%\",\"app\":\"%AP%\",\"title\":\"%TT%\",\"sub\":\"%SB%\",\"style\":\"%SY%\",\"color\":\"%CL%\",\"anim\":\"%AN%\",\"dur\":%DR%,\"sticky\":%SK%}" >nul 2>&1
exit /b 0
