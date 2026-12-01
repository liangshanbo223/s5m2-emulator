# V3.7 快门与 SG1 同步沿实验

本目录保存 `feat` 的现场证据和复测工具。基线试验在原厂照片 P 档、单拍、JPEG FINE 和空卡上完成。键扫值依次为 0、1、3、1、0，对应半按和全按的逻辑值分别为 `0x100` 和 `0x300`。当时的 JPEG 参数均为零，固件的拍摄结束回调报告 `BLANKING_OVER`，卡上已创建四个数据库文件，`DCIM` 为空。[快门与参数读数](evidence/p-fine-keys.txt) · [原厂 IEFW 日志](evidence/p-fine-iefw.txt) · [FAT32 目录](evidence/p-fine-card.txt)

在单独一次 TDNR 试验中，原厂配置的两个 DDR 平面与结构测试帧逐字节相同，可以据此确认数据传输。[DMA 字节数及 SHA-256](evidence/frame-dma.txt)

## 重建 SG1 正负沿对照

在仓库根目录执行，使用 `feat` 的构建与 V3.7 固件。先按[项目说明](../../../README.md)准备启动输入。以下示例使用 macOS，两个配置共用同一份固件、构建和测试帧。

```bash
./emulator/build.sh
python3 emulator/tests/tdnr-frames.py
mkdir -p work/sg/frames work/sg/A work/sg/B
clang -shared -fPIC -O2 -undefined dynamic_lookup \
  -I work/qemu-s5m2/qemu-9.2.4/include/qemu $(pkg-config --cflags glib-2.0) \
  emulator/experiments/capture/sg-phase.c -o work/sg/sg-phase.dylib
python3 emulator/tools/make-sd-card.py work/sg/base.raw
cp -c work/sg/base.raw work/sg/A/slot1.raw
cp -c work/sg/base.raw work/sg/B/slot1.raw
```

`cp -c` 在 macOS APFS 上创建相互独立的卡镜像。新试验使用新目录和空卡。以下脚本在本地重新生成记录中的三种不透明测试图案，以及 1284×860 帧的参考哈希。它们用来检查传输内容和中断时序。

```bash
python3 - <<'PY'
import hashlib
from pathlib import Path

for width, height, pitch in ((3004, 1688, 2304), (1284, 860, 1280), (1284, 724, 1280)):
    target = Path(f"work/sg/frames/{width}x{height}-p{pitch}.imcomp")
    with target.open("wb") as output:
        for base in (29, 137):
            for y in range(height):
                cycle = bytes((base + 7 * y + 11 * x) % 256 for x in range(256))
                output.write((cycle * ((pitch + 255) // 256))[:pitch])
    print(target.name, hashlib.sha256(target.read_bytes()).hexdigest())
PY
```

1284×860 帧应得到 `5911caa9e8921eb52ef7faf8f401588ce30252991f0b08c80c6cb000d46f59e4`。分别设置 `trial=A` 和 `trial=B` 运行下面同一段命令。A 以 SGCTL1 位 16 为 1 时帧首下降解释波形，B 将其翻转。开关由环境变量是否存在决定。

```bash
trial=A
(
  unset S5M2_TEST_SG_INVERT
  if [ "$trial" = B ]; then export S5M2_TEST_SG_INVERT=1; fi
  export S5M2_FW_TRACE=isp S5M2_ISP_EXPERIMENTAL=1
  export S5M2_TDNR_FRAMES="$PWD/work/sg/frames"
  export S5M2_LOG="$PWD/work/sg/$trial/uart.log"
  ./emulator/run.sh --camera-ui --sd-image "work/sg/$trial/slot1.raw" \
    --qemu-args -monitor none -qmp "unix:work/sg/$trial/q.sock,server=on,wait=off" \
    -plugin "$PWD/work/sg/sg-phase.dylib"
) >"work/sg/$trial/boot.log" 2>&1
```

用窗口完成时区、时钟和镜头确认，按 P 和 1，检查取景页的 P 档、单拍及 JPEG FINE。在另一个终端到同一仓库根目录，按实际运行组设置 `trial`。以下快门脚本记录键扫、逻辑键、OSD 和编码参数，分别保存按前、半按、全按、释放后的截图。

```bash
trial=A
python3 emulator/experiments/capture/shutter.py "work/sg/$trial/q.sock" \
  "work/sg/$trial/shutter" >"work/sg/$trial/shutter.txt"
python3 emulator/tools/observe-camera.py "work/sg/$trial/q.sock" \
  --isp-wait --isp-log "work/sg/$trial/iefw.txt"
```

退出当前 QEMU 后再进行另一组。对照相同起始设置、按键顺序与按住时间，在两个 `boot.log` 中比较正负沿、标志变化以及 `StartRangeOut` 的位置。

```bash
python3 emulator/experiments/capture/summary-sg.py work/sg/A/boot.log work/sg/B/boot.log
```

V3.7 正沿、负沿入口分别为 `0x11d7f3070` 和 `0x11d7f32f0`，`vd` 记录监控字 `0x117cd5d28`。在一段 A 组记录中，负沿读到 0，随后正沿读到 1，再出现两次参数 `0x800000` 的事件投递。另有原厂工作任务报告 `StartRangeOut` 和 `BLANKING_OVER`。跟踪时间 `at` 使用宿主单调时钟微秒；每个正负沿入口最多采 2000 次。原 A/B 试验停在首次设置的不同阶段，两种方案都命中过超出窗口的分支，相同条件下的单拍比较仍待进行。[原始事件摘录](evidence/sg-a-edges.txt) · [A 组固件报错](evidence/sg-a-iefw.txt) · [三次运行的计数](evidence/sg-counts.txt)

## 核对候选键位

`feat` 将 W、I、D 分别接到候选白平衡、ISO 和显示按键。先从待机截取一张基线图，短按一个键，待画面更新后再次截图。对白平衡、ISO 分别检查原厂页面标题、能否用方向键改值及退出后是否保留。对 D 比较取景信息层的可见变化。各次从相同待机状态开始，记录键和固件可见结果。

```bash
python3 emulator/tools/observe-camera.py work/sg/A/q.sock --osd --screen work/sg/A/before-key.ppm
# 在相机窗口内按候选键并等画面更新。
python3 emulator/tools/observe-camera.py work/sg/A/q.sock --osd --screen work/sg/A/after-key.ppm
```

已有记录确认了候选 ADC 接线和构建。仍需要原厂界面完成上述验证；原有应用层按快门命令跟踪仅到达按键前的采样阶段。拍照验收要有全按后在空卡新生成、可独立解码的 JPEG，再用同一张卡冷启动并由原厂回放核对。
