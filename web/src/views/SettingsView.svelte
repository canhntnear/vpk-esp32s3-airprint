<script lang="ts">
  import { onMount } from 'svelte';
  import Wifi from '@lucide/svelte/icons/wifi';
  import Usb from '@lucide/svelte/icons/usb';
  import Upload from '@lucide/svelte/icons/upload';
  import RefreshCw from '@lucide/svelte/icons/refresh-cw';
  import Save from '@lucide/svelte/icons/save';
  import Printer from '@lucide/svelte/icons/printer';
  import RotateCcw from '@lucide/svelte/icons/rotate-ccw';
  import { toast } from '../lib/ui.svelte';

  type SettingsData = {
    printer_name: string;
    hostname: string;
    ap_ssid: string;
    ap_pass_set: boolean;
    wifi_ssid: string;
    wifi_pass_set: boolean;
    driver_override: string;
    ip: string;
    wifi_connected: boolean;
    ap_active: boolean;
    rssi: number;
    free_heap: number;
    free_psram: number;
    ota_partition: string;
    app_version: string;
    active_driver: string;
    active_model: string;
    raw9100_jobs?: number;
    raw9100_bytes?: number;
    raw9100_active?: boolean;
    raw9100_last_client?: string;
  };

  type WifiAp = { ssid: string; rssi: number; open: boolean };
  type DriverInfo = { id: string; make_model: string; color: boolean; scanner: boolean };
  type UsbProbeData = {
    connected: boolean;
    vid?: string;
    pid?: string;
    manufacturer?: string;
    product?: string;
    serial?: string;
    device_id?: string;
    bidirectional?: boolean;
    scanner_present?: boolean;
    matched_driver: string;
    active_driver: string;
    driver_override: string;
    drivers: DriverInfo[];
  };

  let sys = $state<SettingsData | null>(null);
  let usb = $state<UsbProbeData | null>(null);
  let aps = $state<WifiAp[]>([]);

  // Form fields
  let printerName = $state('VPK AirPrint');
  let hostname = $state('mayinvpk');
  let apSsid = $state('VPK AirPrint');
  let apPass = $state('');
  let wifiSsid = $state('');
  let wifiPass = $state('');
  let driverOverride = $state('');

  let loading = $state(false);
  let scanningWifi = $state(false);
  let probingUsb = $state(false);
  let saving = $state(false);

  // OTA state
  let otaFile = $state<File | null>(null);
  let otaUploading = $state(false);
  let otaProgress = $state(0);
  let otaStatus = $state('');
  let otaInput: HTMLInputElement;

  async function loadAll() {
    loading = true;
    try {
      const [sRes, uRes] = await Promise.all([fetch('/api/settings'), fetch('/api/usb/probe')]);
      if (sRes.ok) {
        const s = (await sRes.json()) as SettingsData;
        sys = s;
        printerName = s.printer_name || 'VPK AirPrint';
        hostname = s.hostname || 'mayinvpk';
        apSsid = s.ap_ssid || 'VPK AirPrint';
        wifiSsid = s.wifi_ssid || '';
        driverOverride = s.driver_override || '';
      }
      if (uRes.ok) {
        usb = (await uRes.json()) as UsbProbeData;
      }
    } catch (e) {
      toast(`Không tải được cấu hình: ${(e as Error).message}`, 'error');
    } finally {
      loading = false;
    }
  }

  async function scanWifi() {
    scanningWifi = true;
    try {
      const r = await fetch('/api/wifi/scan');
      if (!r.ok) throw new Error(`HTTP ${r.status}`);
      aps = (await r.json()) as WifiAp[];
      toast(`Tìm thấy ${aps.length} mạng Wi-Fi 2.4GHz`, 'ok');
    } catch (e) {
      toast(`Lỗi quét Wi-Fi: ${(e as Error).message}`, 'error');
    } finally {
      scanningWifi = false;
    }
  }

  async function probeUsb() {
    probingUsb = true;
    try {
      const r = await fetch('/api/usb/probe');
      if (!r.ok) throw new Error(`HTTP ${r.status}`);
      usb = (await r.json()) as UsbProbeData;
      toast(usb.connected ? `Đã dò thấy USB ${usb.vid}:${usb.pid}` : 'Chưa phát hiện máy in USB', usb.connected ? 'ok' : 'info');
    } catch (e) {
      toast(`Lỗi dò USB: ${(e as Error).message}`, 'error');
    } finally {
      probingUsb = false;
    }
  }

  async function saveSettings(reboot: boolean) {
    saving = true;
    try {
      const payload: Record<string, unknown> = {
        printer_name: printerName.trim() || 'VPK AirPrint',
        hostname: hostname.trim().toLowerCase().replace(/[^a-z0-9-]/g, '') || 'mayinvpk',
        ap_ssid: apSsid.trim() || 'VPK AirPrint',
        wifi_ssid: wifiSsid.trim(),
        driver_override: driverOverride,
        reboot,
      };
      if (wifiPass.length > 0) payload.wifi_pass = wifiPass;
      if (apPass.length > 0) payload.ap_pass = apPass;

      const r = await fetch('/api/settings', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify(payload),
      });
      const data = await r.json();
      if (!r.ok || !data.ok) throw new Error(data.error || `HTTP ${r.status}`);
      toast(
        reboot
          ? `Đã lưu! Thiết bị đang khởi động lại (http://${payload.hostname}.local)`
          : 'Đã lưu cấu hình thành công',
        'ok'
      );
      if (!reboot) await loadAll();
    } catch (e) {
      toast(`Lưu thất bại: ${(e as Error).message}`, 'error');
    } finally {
      saving = false;
    }
  }

  async function applyDriverOnly() {
    await saveSettings(false);
    await probeUsb();
  }

  async function printTestPage() {
    try {
      const r = await fetch('/api/test-page', { method: 'POST' });
      const d = await r.json();
      if (!r.ok || !d.ok) throw new Error(d.error || `HTTP ${r.status}`);
      toast('Đã gửi lệnh in trang thử!', 'ok');
    } catch (e) {
      toast(`Không thể in thử: ${(e as Error).message}`, 'error');
    }
  }

  async function rebootDevice() {
    try {
      await fetch('/api/reboot', { method: 'POST' });
      toast('Thiết bị đang khởi động lại...', 'ok');
    } catch (e) {
      toast(`Lỗi khởi động lại: ${(e as Error).message}`, 'error');
    }
  }

  function onPickOta(e: Event) {
    const f = (e.target as HTMLInputElement).files?.[0] || null;
    otaFile = f;
    otaProgress = 0;
    otaStatus = f ? `Đã chọn: ${f.name} (${(f.size / 1024).toFixed(1)} KB)` : '';
  }

  function uploadOta() {
    if (!otaFile) return;
    if (!otaFile.name.toLowerCase().endsWith('.bin')) {
      toast('Vui lòng chọn file firmware .bin hợp lệ', 'error');
      return;
    }
    otaUploading = true;
    otaProgress = 0;
    otaStatus = 'Đang nạp firmware lên ESP32-S3...';

    const xhr = new XMLHttpRequest();
    xhr.open('POST', '/api/ota');
    xhr.setRequestHeader('Content-Type', 'application/octet-stream');
    xhr.upload.onprogress = (ev) => {
      if (ev.lengthComputable) otaProgress = Math.round((ev.loaded / ev.total) * 100);
    };
    xhr.onload = () => {
      otaUploading = false;
      try {
        const res = JSON.parse(xhr.responseText);
        if (xhr.status === 200 && res.ok) {
          otaProgress = 100;
          otaStatus = `Nạp thành công (${(res.bytes / 1024).toFixed(1)} KB → ${res.partition}). Đang khởi động lại...`;
          toast('Nạp firmware thành công! Đợi 5–10 giây rồi tải lại trang.', 'ok');
        } else {
          otaStatus = `Lỗi: ${res.error || xhr.status}`;
          toast(otaStatus, 'error');
        }
      } catch {
        otaStatus = `Lỗi phản hồi (HTTP ${xhr.status})`;
        toast(otaStatus, 'error');
      }
    };
    xhr.onerror = () => {
      otaUploading = false;
      otaStatus = 'Mất kết nối trong khi nạp firmware';
      toast(otaStatus, 'error');
    };
    xhr.send(otaFile);
  }

  function kb(bytes?: number): string {
    return bytes != null ? `${Math.round(bytes / 1024)} KB` : '—';
  }

  onMount(loadAll);
</script>

<div class="grid">
  <!-- Thong tin he thong -->
  <section class="card card-pad full">
    <div class="row wrap">
      <div class="grow">
        <h1>Cài đặt &amp; Firmware mở rộng</h1>
        <p class="muted small">
          Tên miền nội bộ: <b class="mono">http://{hostname}.local</b> · IP: <b class="mono">{sys?.ip || '—'}</b> ·
          Phân vùng: <b class="mono">{sys?.ota_partition || '—'}</b> · RAM trống: <b>{kb(sys?.free_heap)}</b> ·
          PSRAM trống: <b>{kb(sys?.free_psram)}</b>
        </p>
      </div>
      <div class="row">
        <button class="btn ghost" onclick={loadAll} disabled={loading}>
          <RefreshCw size={16} /> Làm mới
        </button>
        <button class="btn ghost" onclick={rebootDevice}>
          <RotateCcw size={16} /> Khởi động lại
        </button>
      </div>
    </div>
  </section>

  <!-- Cau hinh Wi-Fi & Dinh danh -->
  <section class="card card-pad">
    <div class="row head">
      <Wifi size={19} />
      <h2>Định danh &amp; Wi-Fi</h2>
    </div>

    <div class="fields">
      <label>
        <span>Tên máy in AirPrint (iPhone / Mac / Android)</span>
        <input bind:value={printerName} placeholder="VPK AirPrint" maxlength="63" />
      </label>

      <label>
        <span>Tên miền nội bộ (Hostname)</span>
        <div class="suffix-row">
          <input bind:value={hostname} placeholder="mayinvpk" maxlength="32" />
          <span class="muted mono">.local</span>
        </div>
      </label>

      <div class="two">
        <label>
          <span>Tên Wi-Fi AP phát ra</span>
          <input bind:value={apSsid} placeholder="VPK AirPrint" maxlength="32" />
        </label>
        <label>
          <span>Mật khẩu AP (≥ 8 ký tự, trống = mở)</span>
          <input
            type="password"
            bind:value={apPass}
            placeholder={sys?.ap_pass_set ? '•••••• (giữ nguyên)' : 'Đang mở (không mật khẩu)'}
            maxlength="64"
          />
        </label>
      </div>

      <div class="divider"></div>

      <div class="row">
        <span class="grow small muted">Wi-Fi kết nối (2.4 GHz)</span>
        <button class="btn ghost small-btn" onclick={scanWifi} disabled={scanningWifi}>
          <RefreshCw size={14} /> {scanningWifi ? 'Đang quét…' : 'Quét Wi-Fi'}
        </button>
      </div>

      {#if aps.length}
        <div class="ap-list">
          {#each aps as ap}
            <button
              type="button"
              class="ap-item"
              class:selected={wifiSsid === ap.ssid}
              onclick={() => (wifiSsid = ap.ssid)}
            >
              <span class="ellipsis">{ap.ssid}</span>
              <span class="muted small">{ap.rssi} dBm {ap.open ? '· Mở' : ''}</span>
            </button>
          {/each}
        </div>
      {/if}

      <div class="two">
        <label>
          <span>Tên Wi-Fi (SSID)</span>
          <input bind:value={wifiSsid} placeholder="Nhập hoặc chọn Wi-Fi" maxlength="32" />
        </label>
        <label>
          <span>Mật khẩu Wi-Fi</span>
          <input
            type="password"
            bind:value={wifiPass}
            placeholder={sys?.wifi_pass_set ? '•••••• (giữ nguyên)' : 'Nhập mật khẩu'}
            maxlength="64"
          />
        </label>
      </div>
    </div>

    <div class="actions row wrap">
      <button class="btn primary" onclick={() => saveSettings(true)} disabled={saving}>
        <Save size={16} /> Lưu &amp; Khởi động lại
      </button>
      <button class="btn" onclick={() => saveSettings(false)} disabled={saving}>Lưu nhanh</button>
    </div>
  </section>

  <!-- Do may in USB & Chon driver tuy chinh -->
  <section class="card card-pad">
    <div class="row head">
      <Usb size={19} />
      <h2 class="grow">Dò máy in USB &amp; Driver tùy chỉnh</h2>
      <button class="btn ghost small-btn" onclick={probeUsb} disabled={probingUsb}>
        <RefreshCw size={14} /> {probingUsb ? 'Đang dò…' : 'Dò USB'}
      </button>
    </div>

    {#if usb?.connected}
      <div class="probe-box">
        <div><span class="muted">VID:PID</span> <b class="mono">{usb.vid}:{usb.pid}</b></div>
        <div><span class="muted">Hãng / Model</span> <b>{usb.manufacturer || '—'} {usb.product || ''}</b></div>
        <div><span class="muted">Serial</span> <span class="mono">{usb.serial || '—'}</span></div>
        <div>
          <span class="muted">Giao tiếp</span>
          <span>{usb.bidirectional ? '2 chiều (Bi-dir)' : '1 chiều'} · {usb.scanner_present ? 'Có Scanner' : 'Không Scanner'}</span>
        </div>
        <div>
          <span class="muted">Driver tự nhận</span>
          <b>{usb.matched_driver || 'Chưa có trong danh sách (máy in lạ)'}</b>
        </div>
        {#if usb.device_id}
          <div class="dev-id mono">{usb.device_id}</div>
        {/if}
      </div>
    {:else}
      <p class="muted small">
        Chưa phát hiện máy in trên cổng USB OTG. Hãy cắm cáp OTG vào cổng <b>USB</b> của ESP32-S3, bật nguồn máy in rồi bấm <b>Dò USB</b>.
      </p>
    {/if}

    <div class="fields" style="margin-top: 14px">
      <label>
        <span>Driver sử dụng (chọn ép cho máy in tùy chỉnh)</span>
        <select bind:value={driverOverride}>
          <option value="">Tự động dò theo VID/PID (Auto)</option>
          {#each usb?.drivers || [] as d}
            <option value={d.id}>
              {d.make_model} ({d.id}){d.scanner ? ' · +Scan' : ''}
            </option>
          {/each}
        </select>
      </label>
    </div>

    <div class="actions row wrap">
      <button class="btn primary" onclick={applyDriverOnly} disabled={saving}>Áp dụng Driver</button>
      <button class="btn" onclick={printTestPage}>
        <Printer size={16} /> In trang thử
      </button>
    </div>
  </section>

  <!-- RAW TCP 9100 Universal Print Server -->
  <section class="card card-pad full">
    <div class="row wrap head">
      <Printer size={19} />
      <h2 class="grow">In đa năng qua cổng RAW TCP 9100 (Mọi máy in USB)</h2>
      <span class="pill {sys?.raw9100_active ? 'busy' : 'ok'}">
        <span class="dot"></span>{sys?.raw9100_active ? 'Đang nhận lệnh in' : 'Sẵn sàng · Port 9100'}
      </span>
    </div>
    <p class="muted small">
      Địa chỉ cổng in: <b class="mono">{hostname}.local:9100</b> (hoặc <b class="mono">{sys?.ip || '192.168.4.1'}:9100</b>) ·
      Đã in: <b>{sys?.raw9100_jobs ?? 0}</b> job ({kb(sys?.raw9100_bytes ?? 0)})
      {#if sys?.raw9100_last_client} · Máy gần nhất: <b class="mono">{sys.raw9100_last_client}</b>{/if}
    </p>
    <p class="muted small" style="margin-top: 6px">
      <b>Cách thêm trên Windows (dùng cho mọi máy in HP / Canon / Brother / Epson / Xprinter…):</b>
      Control Panel → Devices and Printers → Add a printer → Add a local/network printer using IP → chọn
      <b>TCP/IP Device</b> → nhập <span class="mono">{sys?.ip || `${hostname}.local`}</span> (Port 9100, giao thức RAW) → chọn đúng driver hãng của máy in.
    </p>
  </section>

  <!-- Nap Firmware mo rong (OTA .bin) -->
  <section class="card card-pad full">
    <div class="row head">
      <Upload size={19} />
      <h2>Nạp Firmware mở rộng cho máy in tùy chỉnh (Web OTA)</h2>
    </div>
    <p class="muted small">
      Tải trực tiếp file firmware <code>.bin</code> (đã tích hợp driver mở rộng cho dòng máy in khác) lên phân vùng OTA
      dự phòng (tối đa 4 MB). Thiết bị sẽ tự kiểm tra chữ ký ảnh ESP32 và khởi động lại sau khi nạp xong.
    </p>

    <div class="ota-row row wrap">
      <input bind:this={otaInput} type="file" accept=".bin,application/octet-stream" hidden onchange={onPickOta} />
      <button class="btn" onclick={() => otaInput.click()} disabled={otaUploading}>Chọn file .bin</button>
      <button class="btn primary" onclick={uploadOta} disabled={!otaFile || otaUploading}>
        <Upload size={16} /> {otaUploading ? `Đang nạp ${otaProgress}%…` : 'Nạp Firmware ngay'}
      </button>
      {#if otaStatus}
        <span class="small muted">{otaStatus}</span>
      {/if}
    </div>

    {#if otaUploading || otaProgress > 0}
      <div class="bar" style="margin-top: 12px">
        <div style:width={otaProgress + '%'}></div>
      </div>
    {/if}
  </section>
</div>

<style>
  .grid {
    display: grid;
    grid-template-columns: 1fr 1fr;
    gap: 18px;
  }
  .full {
    grid-column: 1 / -1;
  }
  .head {
    gap: 8px;
    margin-bottom: 12px;
  }
  .head h2 {
    margin: 0;
  }
  .fields {
    display: grid;
    gap: 11px;
  }
  label {
    display: grid;
    gap: 5px;
    font-size: 0.85rem;
  }
  label > span {
    color: var(--muted);
  }
  input,
  select {
    width: 100%;
    padding: 9px 11px;
    border-radius: 9px;
    border: 1px solid var(--border);
    background: var(--bg);
    color: var(--text);
    font: inherit;
  }
  .suffix-row {
    display: flex;
    align-items: center;
    gap: 8px;
  }
  .two {
    display: grid;
    grid-template-columns: 1fr 1fr;
    gap: 10px;
  }
  .divider {
    height: 1px;
    background: var(--border);
    margin: 4px 0;
  }
  .actions {
    margin-top: 14px;
  }
  .ota-row {
    margin-top: 12px;
    gap: 10px;
  }
  .small-btn {
    padding: 6px 10px;
    font-size: 0.82rem;
  }
  .mono {
    font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  }
  .ap-list {
    display: grid;
    gap: 5px;
    max-height: 150px;
    overflow: auto;
    padding: 4px;
    border: 1px solid var(--border);
    border-radius: 10px;
    background: var(--bg);
  }
  .ap-item {
    display: flex;
    justify-content: space-between;
    align-items: center;
    gap: 10px;
    padding: 7px 10px;
    border: 0;
    border-radius: 7px;
    background: transparent;
    color: var(--text);
    cursor: pointer;
    text-align: left;
  }
  .ap-item:hover,
  .ap-item.selected {
    background: var(--accent-soft);
  }
  .probe-box {
    display: grid;
    gap: 6px;
    padding: 12px;
    border-radius: 10px;
    background: var(--bg);
    border: 1px solid var(--border);
    font-size: 0.88rem;
  }
  .dev-id {
    margin-top: 4px;
    padding: 8px;
    border-radius: 7px;
    background: var(--surface-2);
    font-size: 0.76rem;
    word-break: break-all;
  }
  @media (max-width: 900px) {
    .grid,
    .two {
      grid-template-columns: 1fr;
    }
  }
</style>
