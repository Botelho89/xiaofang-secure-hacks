# Home Assistant & Motion Notifications Guide

Connect your XiaoFang 1S camera to **Home Assistant** for live video, instant push notifications with a snapshot attached, optional on-demand video recording, and automatic Home/Away arming — 100% on your local network with no cloud required.

---

## What you get

* **Live 1080p video + audio** inside Home Assistant (`Generic Camera` over RTSP).
* **Instant push notifications with a photo** on your phone when the camera's hardware motion detector triggers (0% CPU on both the camera and your Raspberry Pi).
* **Optional 15-second MP4 clips** recorded by Home Assistant *only* when motion occurs (no 24/7 video decoding or SD card wear).
* **Auto-Presence (Home / Away):** the camera automatically disarms when your phones are on your home Wi-Fi, and arms itself when everyone leaves.

---

## Step 1: Generate a Snapshot API Token on the camera

1. Open the camera web console: `http://<CAMERA_IP>/` (for example `http://192.168.10.110/`).
2. Go to the **Security** tab.
3. Under **Snapshot API Token**, click **Generate Token**.
4. Copy the snapshot URL shown on the page:
   ```
   http://<CAMERA_IP>/cgi-bin/snapshot.cgi?token=<YOUR_TOKEN>
   ```

> [!TIP]
> You can rotate or disable this token at any time on the **Security** page without changing your web/SSH password.

---

## Step 2: Add the camera to Home Assistant

1. In Home Assistant, go to **Settings → Devices & Services → Add Integration**.
2. Search for **Generic Camera** and fill in:
   * **Still Image URL:** `http://<CAMERA_IP>/cgi-bin/snapshot.cgi?token=<YOUR_TOKEN>`
   * **Stream Source URL:** `rtsp://admin:<RTSP_PASSWORD>@<CAMERA_IP>:554/unicast`
   * **RTSP transport protocol:** `TCP`
   * **Authentication:** `basic` (leave Username/Password blank since credentials are already in the RTSP URL)
3. Submit and confirm the live preview appears.
4. Note the entity ID created by Home Assistant (usually `camera.xiaofang` or `camera.generic_camera` — you can rename it under the entity's settings).

---

## Step 3: Enable the Media Gallery & 7-day auto-cleanup in Home Assistant

Home Assistant includes a built-in **Media** gallery in the sidebar that works both on your home Wi-Fi and remotely in the mobile app.

1. Add these lines to your Home Assistant `configuration.yaml` (and restart Home Assistant once):

```yaml
homeassistant:
  allowlist_external_dirs:
    - /media

shell_command:
  prune_xiaofang_media: "mkdir -p /media/xiaofang && find /media/xiaofang -type f -name '*.jpg' -mtime +7 -delete"
```

2. Create the folder `/media/xiaofang` (or run `shell_command.prune_xiaofang_media` once in **Developer Tools → Actions**).

3. Create a daily cleanup automation (**Settings → Automations & Scenes → Create Automation → Edit in YAML**) so snapshots older than 7 days are pruned automatically:

```yaml
alias: XiaoFang Media Cleanup (7 days)
triggers:
  - trigger: time
    at: "03:00:00"
actions:
  - action: shell_command.prune_xiaofang_media
mode: single
```

---

## Step 4: Create the Motion Alert Automation in Home Assistant

This automation listens for the camera's local HTTP webhook, saves a timestamped snapshot to `/media/xiaofang/`, and sends a high-priority push notification **with that exact photo attached**. Tapping the notification opens the **Media → xiaofang** gallery directly (works over 4G/5G too).

1. In Home Assistant, go to **Settings → Automations & Scenes → Create Automation → Create new automation**.
2. Open the top-right menu (`⋮`) → **Edit in YAML**.
3. Paste the YAML below (replace `xiaofang_motion_secret_123`, `notify.mobile_app_your_phone`, and `camera.xiaofang` with your own values):

```yaml
alias: Motion Alert - XiaoFang
description: Save timestamped snapshot to HA Media and send push notification
triggers:
  - trigger: webhook
    webhook_id: xiaofang_motion_secret_123
    allowed_methods:
      - POST
    local_only: true
conditions: []
actions:
  - variables:
      snap_name: "xiaofang_{{ now().strftime('%Y-%m-%d_%H-%M-%S') }}.jpg"
  - action: camera.snapshot
    target:
      entity_id: camera.xiaofang   # replace with your camera's actual entity_id
    data:
      filename: "/media/xiaofang/{{ snap_name }}"
  - action: notify.mobile_app_your_phone   # replace with your phone's notify action
    data:
      title: >-
        Motion detected ({{ trigger.json.camera if trigger is defined and trigger.json is defined else 'XiaoFang' }})
      message: >-
        Event: {{ trigger.json.event if trigger is defined and trigger.json is defined else 'manual' }}
        ({{ trigger.json.blocks if trigger is defined and trigger.json is defined else 0 }} active blocks)
      data:
        image: "/media/local/xiaofang/{{ snap_name }}"
        clickAction: /media-browser/browser/app%2Cmedia-source%3A%2F%2Fmedia_source%2Flocal%2Fxiaofang
        priority: high
        ttl: 0
        actions:
          - action: URI
            title: Live View
            uri: entityId:camera.xiaofang
mode: single
```

> [!NOTE]
> In Home Assistant, files saved under `/media/xiaofang/` are served to the Companion App at `/media/local/xiaofang/` with authentication and appear automatically in **Media → My Media → xiaofang**.

### Optional: notify multiple phones

Add a second `notify.mobile_app_...` step under `actions:`, or create a Notification Group in Home Assistant so both phones receive the alert.

### Optional: record a 15-second MP4 clip on motion

Add a `camera.record` action right after the notification (saves clips under `/media/xiaofang/` without running 24/7 decoding):

```yaml
  - action: camera.record
    target:
      entity_id: camera.xiaofang
    data:
      filename: "/media/xiaofang/xiaofang_{{ now().strftime('%Y-%m-%d_%H-%M-%S') }}.mp4"
      duration: 15
      lookback: 0
```

4. Click **Save**.

---

## Step 5: Connect the camera Webhook and test it

1. Open `http://<CAMERA_IP>/cgi-bin/motion`.
2. In **Detection Settings**, set **HTTP Webhook URL** to:
   ```
   http://<HOME_ASSISTANT_IP>:8123/api/webhook/xiaofang_motion_secret_123
   ```
   *(Replace `<HOME_ASSISTANT_IP>` with your Raspberry Pi / Home Assistant IP address, omit `:8123` if your Home Assistant runs on port `80`, and match the exact `webhook_id` from Step 3.)*
3. Click **Test Webhook**.
   * You should see **`✓ Delivered (HTTP 200)`** on the page and receive a test notification with a photo on your phone within 1–2 seconds!
4. Configure your detection zones on the **16×12 grid** (click or drag to mark ignored areas in red), enable **Motion Detection**, and click **Save Zones & Settings**.

### Webhook JSON payload reference

Every webhook `POST` sends `Content-Type: application/json` with:

```json
{
  "event": "motion",
  "camera": "iSmartCam",
  "blocks": 12,
  "timestamp": 1797552347,
  "snapshot": "20261217_210500_b12.jpg"
}
```

* `event` is `"motion"` for real detections and `"test"` when triggered by the **Test Webhook** button.

---

## Step 6: Auto-Presence (auto-disarm when you are home)

To stop getting notifications while you or your family are home:

1. **On each Android phone:** open **Wi-Fi settings → your home network → Privacy → Use device MAC** (disables randomized MAC addresses only for your home Wi-Fi).
2. In `http://<CAMERA_IP>/cgi-bin/motion`, scroll to **Auto-Presence (Home / Away by Phone MAC)**.
3. Click **Scan LAN Devices** (~1.5 s) and click **+ Add** next to each phone (up to 6 devices).
4. Check **Auto-disarm when trusted phones are on Wi-Fi**.
5. Leave **Away Timeout** at `5` minutes (gives Android phones a grace period during Doze/deep sleep).
6. *(Optional)* Check **Privacy Mode** if you also want the camera to stop RTSP video and audio completely while anyone is home.
7. Click **Save Zones & Settings**.

The top status card will switch to **Disarmed (Home)** within ~30 seconds when any registered phone is on Wi-Fi, and **Armed (Away)** automatically after all registered phones have left.

---

## Troubleshooting

| Symptom | Likely cause & fix |
| :--- | :--- |
| **Test Webhook** says `Connection failed or timed out` | Check `<HOME_ASSISTANT_IP>`, port `8123`, and ensure the URL starts with `http://` (the camera only supports local HTTP, not HTTPS). |
| **Test Webhook** returns `HTTP 405` or `HTTP 404` | Make sure the automation in Home Assistant is **saved and enabled**, has `allowed_methods: [POST]`, and the `webhook_id` matches the URL exactly. |
| Notification arrives without a photo | Verify the `Generic Camera` still image works in Home Assistant and that `image: /api/camera_proxy/<your_entity_id>` matches your camera's exact entity ID. |
| Auto-Presence shows `Away` while you are home | Check that **Use device MAC** (not randomized MAC) is enabled on your phone for your home Wi-Fi, or increase **Away Timeout** to `8–10` minutes. |
| Too many motion alerts from shadows/curtains | Mask out noisy areas in the **16×12 grid**, lower **Sensitivity** (try `45–55`), or raise **Min Active Blocks** (try `6–10`). |
