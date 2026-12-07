# BLE 控制接入手册

手机或电脑通过 BLE 控制 WS2812 灯珠和蜂鸣器。

## 设备与连接

- 设备名：`AILIGHT` + MAC 末两字节，如 `AILIGHT12AB`。
- 主广播含服务 UUID `0xFFE0`，扫描响应含完整名称。
- Service Data（AD Type `0x16`）：`E0 FF` + ASCII `AILIGHT` + MAC 末两字节（低字节在前）。
- 无需配对，仅支持一个连接。连接后停止广播；断开后约 0.3 秒恢复广播，蓝灯以 500ms 周期闪烁。
- 连接建立时灯带熄灭，需重新写入颜色。
- 默认 LE 1M PHY。

## GATT 服务

| 项目 | UUID | 属性 | 数据格式 |
| --- | --- | --- | --- |
| 灯控服务 | `0xFFE0` | Primary Service | — |
| 全灯颜色 | `0xFFE1` | Read / Write | 3 字节 `R G B` |
| 单灯颜色 | `0xFFE2` | Read / Write | 写 4 字节 `index R G B`；读每颗灯 3 字节 |
| 蜂鸣器开关 | `0xFFE3` | Read / Write | 1 字节，`0` 关，`1` 开 |
| 蜂鸣器音量 | `0xFFE4` | Read / Write | 1 字节，`0–100` |

Base UUID 为 `0000FFE0-0000-1000-8000-00805F9B34FB`。

### 写入规则

- 必须整包一次写入，长度固定为 3 / 4 / 1 字节，不支持分块或带偏移的长写入；发送原始字节，不要发 ASCII 字符串。
- `0xFFE1`：设置全部灯珠；读取返回最近一次写入值，连接后为 `00 00 00`。
- `0xFFE2`：`index` 从 `0` 开始，当前 3 颗灯，合法范围 `0–2`，越界返回 ATT `0x80`。读取返回全部灯珠颜色，共 9 字节（`RGBRGBRGB`），数据较长时按 MTU 分片读取。
- 每次有效灯色写入后立即刷新一帧 WS2812；重复写入相同颜色也会刷新。
- 蜂鸣器约 `4300 Hz`，音量通过占空比调节，运行中修改立即生效；关闭时写入则保存设置。
- 开关或音量超范围会返回 ATT 错误。
- 特征无 Notify / Indicate，需主动读取同步状态。

## 客户端流程

用 `0xFFE0`（或 `AILIGHT` 名称）扫描并连接，发现服务后按上表整包写入；结束时将 `0xFFE3` 写 `0` 并断开。

## Python 示例

安装依赖：`python -m pip install bleak`（Python 3.10+）。

```python
import asyncio
from bleak import BleakClient, BleakScanner

SERVICE_UUID = "0000ffe0-0000-1000-8000-00805f9b34fb"
LED_ALL_UUID = "0000ffe1-0000-1000-8000-00805f9b34fb"
LED_SINGLE_UUID = "0000ffe2-0000-1000-8000-00805f9b34fb"
BUZZER_ENABLE_UUID = "0000ffe3-0000-1000-8000-00805f9b34fb"
BUZZER_VOLUME_UUID = "0000ffe4-0000-1000-8000-00805f9b34fb"


async def main():
    device = await BleakScanner.find_device_by_filter(
        lambda d, adv: (
            SERVICE_UUID in (adv.service_uuids or [])
            or (d.name is not None and d.name.startswith("AILIGHT"))
        ),
        timeout=10.0,
    )
    if device is None:
        raise RuntimeError("未找到 AILIGHT 设备")

    async with BleakClient(device) as client:
        if client.services.get_service(SERVICE_UUID) is None:
            raise RuntimeError(f"缺少服务 {SERVICE_UUID}")

        # 全灯橙色
        await client.write_gatt_char(LED_ALL_UUID, bytes([255, 96, 0]), response=True)
        # 第 2 颗灯（index=1）设为蓝色
        await client.write_gatt_char(LED_SINGLE_UUID, bytes([1, 0, 0, 255]), response=True)

        # 音量 60%，鸣叫 1 秒
        await client.write_gatt_char(BUZZER_VOLUME_UUID, bytes([60]), response=True)
        await client.write_gatt_char(BUZZER_ENABLE_UUID, bytes([1]), response=True)
        await asyncio.sleep(1)
        await client.write_gatt_char(BUZZER_ENABLE_UUID, bytes([0]), response=True)

        led_state = await client.read_gatt_char(LED_SINGLE_UUID)
        print([tuple(led_state[i:i + 3]) for i in range(0, len(led_state), 3)])
        color = await client.read_gatt_char(LED_ALL_UUID)
        print(f"全灯颜色: R={color[0]} G={color[1]} B={color[2]}")


asyncio.run(main())
```

若 Bleak 版本不支持 `client.services` 自动发现，连接后先执行 `await client.get_services()`。

## 调试提示

- 扫描不到：确认已上电、未被其他 Central 连接，并开启主动扫描。
- 连上无反应：确认使用 `0xFFE0` 服务及 `0xFFE1–0xFFE4` 特征，原始字节整包写入。
- 写入失败：检查长度和范围（灯色 3/4 字节、`index < 3`、开关 `0/1`、音量 `0–100`）。
- 快速验证：向 `0xFFE1` 写 `FF 00 00` 应全红，写 `00 00 00` 应全灭。
- 只有一颗变色：检查是否误写 `0xFFE1`（全灯）。
- 末灯偶尔不亮：确认 `WS2812_LED_NUM`（`src/ws2812.h`，默认 3）与实际灯数一致；检查共地、5V 供电余量，必要时在 DIN 加 74AHCT125 电平转换。
- 连接后灯灭：固件预期行为，重新写入颜色即可。
