#include "web_server.h"
#include "buzzer_control.h"  // Mengembalikan kontrol buzzer
#include <WiFi.h>
#include <WebServer.h>
#include <LittleFS.h>

WebServer server(80);
File fsUploadFile;

// Mengambil kendali paksa atas layar LCD dari lcd_control.cpp
extern int ui_state;
extern bool force_redraw;
extern int last_ui_state;

// Status penanda Web Server nyala/mati
bool is_web_server_running = false;
static bool mp3_upload_valid = false;

static String sanitize_basename(String name) {
  name.trim();
  name.replace("\\", "/");
  int slash = name.lastIndexOf('/');
  if (slash >= 0) {
    name = name.substring(slash + 1);
  }
  if (name.indexOf("..") >= 0) return "";
  return name;
}

static bool is_mp3_filename(const String& name) {
  return (name.endsWith(".mp3") || name.endsWith(".MP3")) && name.length() > 4;
}

// ==========================================
// DESAIN HTML ROOT (QRIS - TEMA BIRU, 100% OFFLINE)
// ==========================================
const char html_qris[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>QRIS Sound Box - Image Upload</title>
    <style>
        body { font-family: 'Segoe UI', Tahoma, Geneva, Verdana, sans-serif; background-color: #f0f2f5; margin: 0; padding: 20px; color: #333; }
        .container { max-width: 100%; width: 400px; margin: 0 auto; background: white; border-radius: 12px; box-shadow: 0 4px 15px rgba(0,0,0,0.1); padding: 25px; box-sizing: border-box; border-top: 6px solid #1a73e8; }
        h2 { text-align: center; color: #1a73e8; margin-top: 0; margin-bottom: 20px;}
        .box { border: 2px dashed #cbd5e1; border-radius: 10px; padding: 20px; text-align: center; margin-bottom: 20px; background: #f8fafc; }
        .box p.desc { font-size: 13px; color: #64748b; margin-top: 0; margin-bottom: 20px; line-height: 1.4;}
        .file-wrapper { position: relative; overflow: hidden; display: block; margin-bottom: 10px; }
        .file-wrapper input[type=file] { font-size: 100px; position: absolute; left: 0; top: 0; opacity: 0; cursor: pointer; height: 100%; width: 100%; }
        .custom-file-btn { background: #f0f4f8; border: 2px solid #1a73e8; color: #1a73e8; padding: 12px 20px; border-radius: 8px; font-weight: bold; display: block; transition: 0.3s; }
        .file-wrapper:hover .custom-file-btn { background: #e2e8f0; }
        .file-name { font-size: 13px; color: #475569; word-break: break-all; margin-bottom: 20px; font-weight: 500;}
        .btn { background: #1a73e8; color: white; border: none; padding: 14px; width: 100%; border-radius: 8px; font-size: 16px; font-weight: bold; cursor: pointer; transition: background 0.3s; }
        .btn:hover { background: #1557b0; }
        .footer { text-align: center; margin-top: 20px; font-size: 12px; color: #94a3b8; }
        .modal-backdrop { position: fixed; inset: 0; background: rgba(15,23,42,0.55); display: none; align-items: center; justify-content: center; z-index: 9999; padding: 16px; }
        .modal-backdrop.show { display: flex; }
        .modal-card { width: 300px; max-width: 100%; background: #fff; border-radius: 12px; padding: 20px 16px 16px; text-align: center; box-shadow: 0 12px 30px rgba(0,0,0,0.2); }
        .modal-icon { width: 46px; height: 46px; border-radius: 50%; margin: 0 auto 10px; display: flex; align-items: center; justify-content: center; font-size: 22px; font-weight: bold; }
        .ic-ok { background: #dcfce7; color: #16a34a; }
        .ic-err { background: #fee2e2; color: #dc2626; }
        .ic-warn { background: #fef3c7; color: #d97706; }
        .spinner { width: 36px; height: 36px; border: 4px solid #e2e8f0; border-top-color: #1a73e8; border-radius: 50%; margin: 4px auto 12px; animation: spin 0.8s linear infinite; }
        @keyframes spin { to { transform: rotate(360deg); } }
        .modal-title { font-size: 18px; font-weight: 700; color: #1e293b; margin: 0 0 6px; }
        .modal-text { font-size: 14px; color: #475569; margin: 0 0 14px; line-height: 1.4; }
        .modal-actions { display: flex; gap: 8px; justify-content: center; }
        .m-btn { border: none; border-radius: 8px; padding: 9px 18px; font-size: 14px; font-weight: 600; cursor: pointer; }
        .m-btn-ok { background: #1a73e8; color: #fff; }
    </style>
</head>
<body>
    <div class="container">
        <h2>🖼️ Upload QRIS</h2>
        <div class="box">
            <p class="desc">Upload your QR Code / store logo image. The system will automatically resize and fit it to full screen while preserving original proportions.</p>
            <div class="file-wrapper">
                <span class="custom-file-btn">📂 Choose QRIS Image...</span>
                <input type="file" id="imgFile" accept="image/*" onchange="document.getElementById('fileName').innerText = this.files[0] ? this.files[0].name : 'No file chosen';">
            </div>
            <div class="file-name" id="fileName">No file chosen</div>
            <button class="btn" onclick="uploadFile('imgFile', '/upload_jpg', 5.0)">Upload Now</button>
        </div>
        <div class="footer">&copy; 2026 Copyright - QRIS Sound Box Project</div>
    </div>

    <div class="modal-backdrop" id="uiModal">
        <div class="modal-card">
            <div id="mIcon"></div>
            <div class="modal-title" id="mTitle"></div>
            <div class="modal-text" id="mText"></div>
            <div class="modal-actions" id="mActions"></div>
        </div>
    </div>

    <script>
        let modalTimer = null;
        function closeModal() {
            if (modalTimer) { clearTimeout(modalTimer); modalTimer = null; }
            document.getElementById('uiModal').classList.remove('show');
        }
        function showModal({ type = 'ok', title = '', text = '', loading = false, showOk = true, timer = 0 }) {
            if (modalTimer) { clearTimeout(modalTimer); modalTimer = null; }
            const iconEl = document.getElementById('mIcon');
            if (loading) {
                iconEl.innerHTML = '<div class="spinner"></div>';
            } else {
                const map = { ok: ['ic-ok', '✓'], err: ['ic-err', '✕'], warn: ['ic-warn', '!'] };
                const [cls, sym] = map[type] || map.ok;
                iconEl.innerHTML = `<div class="modal-icon ${cls}">${sym}</div>`;
            }
            document.getElementById('mTitle').innerText = title;
            document.getElementById('mText').innerText = text;
            const actEl = document.getElementById('mActions');
            actEl.innerHTML = '';
            if (showOk && !loading) {
                const btn = document.createElement('button');
                btn.className = 'm-btn m-btn-ok';
                btn.innerText = 'OK';
                btn.onclick = closeModal;
                actEl.appendChild(btn);
            }
            document.getElementById('uiModal').classList.add('show');
            if (timer > 0) modalTimer = setTimeout(closeModal, timer);
        }

        function uploadFile(inputId, url, maxMb) {
            const fileInput = document.getElementById(inputId);
            if (fileInput.files.length === 0) {
                showModal({ type: 'warn', title: 'Oops!', text: 'Please select an image file first!' });
                return;
            }
            const file = fileInput.files[0];
            if (file.size > (maxMb * 1024 * 1024)) {
                showModal({ type: 'err', title: 'Failed!', text: `Maximum size is ${maxMb} MB!` });
                return;
            }

            showModal({ loading: true, title: 'Processing Screen...', text: 'Fitting image size to LCD...', showOk: false });

            const reader = new FileReader();
            reader.onload = function(event) {
                const img = new Image();
                img.onload = function() {
                    const iw = img.naturalWidth || img.width;
                    const ih = img.naturalHeight || img.height;
                    const srcCanvas = document.createElement('canvas');
                    srcCanvas.width = iw;
                    srcCanvas.height = ih;
                    const sctx = srcCanvas.getContext('2d');
                    sctx.fillStyle = "#FFFFFF";
                    sctx.fillRect(0, 0, iw, ih);
                    sctx.drawImage(img, 0, 0, iw, ih);

                    let minX = 0, minY = 0, maxX = iw - 1, maxY = ih - 1;
                    try {
                        const imgData = sctx.getImageData(0, 0, iw, ih).data;
                        let found = false;
                        let fMinX = iw, fMinY = ih, fMaxX = -1, fMaxY = -1;
                        for (let py = 0; py < ih; py++) {
                            const rowOffset = py * iw * 4;
                            for (let px = 0; px < iw; px++) {
                                const idx = rowOffset + px * 4;
                                if (imgData[idx] < 240 || imgData[idx + 1] < 240 || imgData[idx + 2] < 240) {
                                    if (px < fMinX) fMinX = px;
                                    if (px > fMaxX) fMaxX = px;
                                    if (py < fMinY) fMinY = py;
                                    if (py > fMaxY) fMaxY = py;
                                    found = true;
                                }
                            }
                        }
                        if (found) { minX = fMinX; minY = fMinY; maxX = fMaxX; maxY = fMaxY; }
                    } catch (e) {}

                    const cropW = maxX - minX + 1;
                    const cropH = maxY - minY + 1;
                    const canvas = document.createElement('canvas');
                    const ctx = canvas.getContext('2d');
                    const TFT_WIDTH = 240, TFT_HEIGHT = 320, QUIET_ZONE = 4;
                    canvas.width = TFT_WIDTH;
                    canvas.height = TFT_HEIGHT;
                    ctx.fillStyle = "#FFFFFF";
                    ctx.fillRect(0, 0, TFT_WIDTH, TFT_HEIGHT);

                    const availW = TFT_WIDTH - (QUIET_ZONE * 2);
                    const availH = TFT_HEIGHT - (QUIET_ZONE * 2);
                    const ratio = Math.min(availW / cropW, availH / cropH);
                    const w = Math.round(cropW * ratio);
                    const h = Math.round(cropH * ratio);
                    const x = Math.round((TFT_WIDTH - w) / 2);
                    const y = Math.round((TFT_HEIGHT - h) / 2);

                    ctx.imageSmoothingEnabled = false;
                    ctx.webkitImageSmoothingEnabled = false;
                    ctx.mozImageSmoothingEnabled = false;
                    ctx.drawImage(srcCanvas, minX, minY, cropW, cropH, x, y, w, h);

                    canvas.toBlob(function(blob) {
                        const formData = new FormData();
                        formData.append('file', blob, 'qris.jpg');
                        sendData(url, formData, fileInput);
                    }, 'image/jpeg', 1.0);
                };
                img.src = event.target.result;
            };
            reader.readAsDataURL(file);
        }

        function sendData(url, formData, fileInput) {
            fetch(url, { method: 'POST', body: formData })
            .then(response => {
                if (response.ok) {
                    showModal({ type: 'ok', title: 'Success!', text: 'File successfully saved.', showOk: false, timer: 2000 });
                    fileInput.value = '';
                    document.getElementById('fileName').innerText = 'No file chosen';
                } else {
                    showModal({ type: 'err', title: 'Failed!', text: 'A system error occurred.' });
                }
            }).catch(() => {
                showModal({ type: 'err', title: 'Error!', text: 'Connection lost.' });
            });
        }
    </script>
</body>
</html>
)rawliteral";

// ==========================================
// DESAIN HTML AUDIO (MP3 - TEMA HIJAU, 100% OFFLINE)
// ==========================================
const char html_audio[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>QRIS Sound Box - Audio Upload</title>
    <style>
        body { font-family: 'Segoe UI', Tahoma, Geneva, Verdana, sans-serif; background-color: #f0f2f5; margin: 0; padding: 20px; color: #333; }
        .container { max-width: 100%; width: 400px; margin: 0 auto; background: white; border-radius: 12px; box-shadow: 0 4px 15px rgba(0,0,0,0.1); padding: 25px; box-sizing: border-box; border-top: 6px solid #28a745; }
        h2 { text-align: center; color: #28a745; margin-top: 0; margin-bottom: 20px;}
        .box { border: 2px dashed #a3cfbb; border-radius: 10px; padding: 20px; text-align: center; margin-bottom: 20px; background: #f8fafc; }
        .box p.desc { font-size: 13px; color: #64748b; margin-top: 0; margin-bottom: 20px; line-height: 1.4;}
        .file-wrapper { position: relative; overflow: hidden; display: block; margin-bottom: 10px; }
        .file-wrapper input[type=file] { font-size: 100px; position: absolute; left: 0; top: 0; opacity: 0; cursor: pointer; height: 100%; width: 100%; }
        .custom-file-btn { background: #f0fdf4; border: 2px solid #28a745; color: #28a745; padding: 12px 20px; border-radius: 8px; font-weight: bold; display: block; transition: 0.3s; }
        .file-wrapper:hover .custom-file-btn { background: #dcfce7; }
        .file-name { font-size: 13px; color: #475569; word-break: break-all; margin-bottom: 20px; font-weight: 500;}
        .btn { background: #28a745; color: white; border: none; padding: 14px; width: 100%; border-radius: 8px; font-size: 16px; font-weight: bold; cursor: pointer; transition: background 0.3s; }
        .btn:hover { background: #1e7e34; }
        .footer { text-align: center; margin-top: 20px; font-size: 12px; color: #94a3b8; }
        table { width:100%; border-collapse: collapse; margin-top:10px; font-size:13px; text-align:left;}
        th, td { padding:10px; border-bottom:1px solid #e2e8f0; color: #475569;}
        th { background-color:#28a745; color:white; border-radius: 4px 4px 0 0;}
        .btn-delete { background-color: #ef4444; color: white; border: none; padding: 6px 12px; border-radius: 6px; cursor: pointer; font-size: 12px; font-weight: bold; transition: background-color 0.2s; }
        .btn-delete:hover { background-color: #dc2626; }
        .modal-backdrop { position: fixed; inset: 0; background: rgba(15,23,42,0.55); display: none; align-items: center; justify-content: center; z-index: 9999; padding: 16px; }
        .modal-backdrop.show { display: flex; }
        .modal-card { width: 300px; max-width: 100%; background: #fff; border-radius: 12px; padding: 20px 16px 16px; text-align: center; box-shadow: 0 12px 30px rgba(0,0,0,0.2); }
        .modal-icon { width: 46px; height: 46px; border-radius: 50%; margin: 0 auto 10px; display: flex; align-items: center; justify-content: center; font-size: 22px; font-weight: bold; }
        .ic-ok { background: #dcfce7; color: #16a34a; }
        .ic-err { background: #fee2e2; color: #dc2626; }
        .ic-warn { background: #fef3c7; color: #d97706; }
        .spinner { width: 36px; height: 36px; border: 4px solid #e2e8f0; border-top-color: #28a745; border-radius: 50%; margin: 4px auto 12px; animation: spin 0.8s linear infinite; }
        @keyframes spin { to { transform: rotate(360deg); } }
        .modal-title { font-size: 18px; font-weight: 700; color: #1e293b; margin: 0 0 6px; }
        .modal-text { font-size: 14px; color: #475569; margin: 0 0 14px; line-height: 1.4; }
        .modal-actions { display: flex; gap: 8px; justify-content: center; }
        .m-btn { border: none; border-radius: 8px; padding: 9px 16px; font-size: 14px; font-weight: 600; cursor: pointer; }
        .m-btn-ok { background: #28a745; color: #fff; }
        .m-btn-danger { background: #ef4444; color: #fff; }
        .m-btn-cancel { background: #64748b; color: #fff; }
    </style>
</head>
<body>
    <div class="container">
        <h2>🎵 Upload Audio</h2>
        <div class="box">
            <p class="desc">Make sure the uploaded audio file is in <b>.MP3 (CBR, Mono)</b> format so the player can play it smoothly.</p>
            <div class="file-wrapper">
                <span class="custom-file-btn">🔈 Choose Audio File...</span>
                <input type="file" id="mp3File" accept=".mp3" onchange="document.getElementById('fileName').innerText = this.files[0] ? this.files[0].name : 'No file chosen';">
            </div>
            <div class="file-name" id="fileName">No file chosen</div>
            <button class="btn" onclick="uploadFile('mp3File', '/upload_mp3', 1.3)">Upload Now</button>
        </div>
        <div id="tableBox"></div>
        <div class="footer">&copy; 2026 Copyright - QRIS Sound Box Project</div>
    </div>

    <div class="modal-backdrop" id="uiModal">
        <div class="modal-card">
            <div id="mIcon"></div>
            <div class="modal-title" id="mTitle"></div>
            <div class="modal-text" id="mText"></div>
            <div class="modal-actions" id="mActions"></div>
        </div>
    </div>

    <script>
        let modalTimer = null;
        function closeModal() {
            if (modalTimer) { clearTimeout(modalTimer); modalTimer = null; }
            document.getElementById('uiModal').classList.remove('show');
        }
        function showModal({ type = 'ok', title = '', text = '', loading = false, showOk = true, confirmText = '', cancelText = 'Cancel', onConfirm = null, timer = 0 }) {
            if (modalTimer) { clearTimeout(modalTimer); modalTimer = null; }
            const iconEl = document.getElementById('mIcon');
            if (loading) {
                iconEl.innerHTML = '<div class="spinner"></div>';
            } else {
                const map = { ok: ['ic-ok', '✓'], err: ['ic-err', '✕'], warn: ['ic-warn', '!'] };
                const [cls, sym] = map[type] || map.ok;
                iconEl.innerHTML = `<div class="modal-icon ${cls}">${sym}</div>`;
            }
            document.getElementById('mTitle').innerText = title;
            document.getElementById('mText').innerText = text;
            const actEl = document.getElementById('mActions');
            actEl.innerHTML = '';
            if (confirmText && onConfirm) {
                const cBtn = document.createElement('button');
                cBtn.className = 'm-btn m-btn-danger';
                cBtn.innerText = confirmText;
                cBtn.onclick = () => { closeModal(); onConfirm(); };
                const xBtn = document.createElement('button');
                xBtn.className = 'm-btn m-btn-cancel';
                xBtn.innerText = cancelText;
                xBtn.onclick = closeModal;
                actEl.appendChild(cBtn);
                actEl.appendChild(xBtn);
            } else if (showOk && !loading) {
                const btn = document.createElement('button');
                btn.className = 'm-btn m-btn-ok';
                btn.innerText = 'OK';
                btn.onclick = closeModal;
                actEl.appendChild(btn);
            }
            document.getElementById('uiModal').classList.add('show');
            if (timer > 0) modalTimer = setTimeout(closeModal, timer);
        }

        function loadFileList() {
            fetch('/api/mp3_list')
            .then(response => response.text())
            .then(html => { document.getElementById('tableBox').innerHTML = html; })
            .catch(err => console.error('Error:', err));
        }

        window.onload = loadFileList;

        function deleteFile(fileName) {
            showModal({
                type: 'warn',
                title: 'Delete File?',
                text: 'Are you sure you want to delete ' + fileName + '?',
                confirmText: 'Yes, Delete!',
                cancelText: 'Cancel',
                onConfirm: () => {
                    fetch('/delete?file=' + encodeURIComponent(fileName), { method: 'DELETE' })
                    .then(response => {
                        if (response.ok) {
                            showModal({ type: 'ok', title: 'Deleted!', text: 'File successfully deleted.', showOk: false, timer: 1500 });
                            loadFileList();
                        } else {
                            showModal({ type: 'err', title: 'Failed!', text: 'Failed to delete file.' });
                        }
                    }).catch(() => {
                        showModal({ type: 'err', title: 'Error!', text: 'Connection lost.' });
                    });
                }
            });
        }

        function uploadFile(inputId, url, maxMb) {
            const fileInput = document.getElementById(inputId);
            if (fileInput.files.length === 0) {
                showModal({ type: 'warn', title: 'Oops!', text: 'Please select an audio file first!' });
                return;
            }
            const file = fileInput.files[0];
            if (file.size > (maxMb * 1024 * 1024)) {
                showModal({ type: 'err', title: 'Failed!', text: `Maximum size is ${maxMb * 1000} KB!` });
                return;
            }

            const formData = new FormData();
            formData.append('file', file);
            showModal({ loading: true, title: 'Uploading...', text: 'Saving MP3 to device...', showOk: false });

            fetch(url, { method: 'POST', body: formData })
            .then(response => {
                if (response.ok) {
                    showModal({ type: 'ok', title: 'Success!', text: 'File successfully saved.', showOk: false, timer: 2000 });
                    fileInput.value = '';
                    document.getElementById('fileName').innerText = 'No file chosen';
                    loadFileList();
                } else {
                    showModal({ type: 'err', title: 'Failed!', text: 'Invalid file or system error.' });
                }
            }).catch(() => {
                showModal({ type: 'err', title: 'Error!', text: 'Connection lost.' });
            });
        }
    </script>
</body>
</html>
)rawliteral";

// ==========================================
// FUNGSI AJAX: MENGIRIM TABEL DAFTAR MP3
// ==========================================
void handleMp3List() {
  String html = "<table><tr><th>File Name</th><th>Size (MB)</th><th>Action</th></tr>";
  File root = LittleFS.open("/");
  File file = root.openNextFile();
  bool hasMp3 = false;

  while (file) {
    String fname = file.name();
    if (is_mp3_filename(fname)) {
      hasMp3 = true;
      float mb = (float)file.size() / (1024.0 * 1024.0);
      String safeName = fname;
      safeName.replace("'", "");
      safeName.replace("\"", "");
      safeName.replace("<", "");
      safeName.replace(">", "");

      html += "<tr><td>/" + safeName + "</td><td>" + String(mb, 3) + "</td>";
      html += "<td><button class=\"btn-delete\" onclick=\"deleteFile('" + safeName + "')\">Delete</button></td></tr>";
    }
    file.close();
    file = root.openNextFile();
  }
  root.close();

  if (!hasMp3) html += "<tr><td colspan='3' style='text-align:center; padding:15px;'>No audio files found</td></tr>";
  html += "</table>";

  server.send(200, "text/html", html);
}

// ==========================================
// HANDLE UPLOAD JPG (DIPAKSA KE /qris.jpg)
// ==========================================
void handleUploadJpg() {
  HTTPUpload& upload = server.upload();

  if (upload.status == UPLOAD_FILE_START) {
    if (LittleFS.exists("/qris.jpg")) {
      LittleFS.remove("/qris.jpg");
    }
    fsUploadFile = LittleFS.open("/qris.jpg", "w");
  } else if (upload.status == UPLOAD_FILE_WRITE) {
    if (fsUploadFile) {
      fsUploadFile.write(upload.buf, upload.currentSize);
    }
  } else if (upload.status == UPLOAD_FILE_END) {
    if (fsUploadFile) {
      fsUploadFile.close();
      Serial.printf("[WEB] Upload /qris.jpg selesai. Ukuran: %u bytes\n", upload.totalSize);
      delay(150);
      play_upload_sound();
      ui_state = 0;
      force_redraw = true;
      last_ui_state = -1;
    }
  } else if (upload.status == UPLOAD_FILE_ABORTED) {
    if (fsUploadFile) {
      fsUploadFile.close();
      Serial.println("[WEB] Upload /qris.jpg dibatalkan.");
    }
  }
}

// ==========================================
// HANDLE UPLOAD MP3 (VALIDASI EKSTENSI .mp3)
// ==========================================
void handleUploadMp3() {
  HTTPUpload& upload = server.upload();

  if (upload.status == UPLOAD_FILE_START) {
    String base = sanitize_basename(upload.filename);
    mp3_upload_valid = is_mp3_filename(base);
    if (!mp3_upload_valid) {
      Serial.printf("[WEB] Upload ditolak, bukan file .mp3 valid: %s\n", upload.filename.c_str());
      return;
    }

    String target = "/" + base;
    if (LittleFS.exists(target)) {
      LittleFS.remove(target);
    }
    fsUploadFile = LittleFS.open(target, "w");
  } else if (upload.status == UPLOAD_FILE_WRITE) {
    if (mp3_upload_valid && fsUploadFile) {
      fsUploadFile.write(upload.buf, upload.currentSize);
    }
  } else if (upload.status == UPLOAD_FILE_END) {
    if (mp3_upload_valid && fsUploadFile) {
      fsUploadFile.close();
      Serial.printf("[WEB] Upload MP3 selesai. Ukuran: %u bytes\n", upload.totalSize);
      delay(150);
      play_upload_sound();
    }
  } else if (upload.status == UPLOAD_FILE_ABORTED) {
    if (fsUploadFile) {
      fsUploadFile.close();
      Serial.println("[WEB] Upload MP3 dibatalkan.");
    }
  }
}

// ==========================================
// INISIALISASI ROUTING (Dipanggil Sekali di Awal)
// ==========================================
void init_web_server() {
  server.on("/", HTTP_GET, []() {
    server.send(200, "text/html", html_qris);
  });

  server.on("/audio", HTTP_GET, []() {
    server.send(200, "text/html", html_audio);
  });

  server.on("/api/mp3_list", HTTP_GET, handleMp3List);

  server.on(
    "/upload_mp3", HTTP_POST, []() {
      if (mp3_upload_valid) {
        server.send(200, "text/plain", "OK");
      } else {
        server.send(400, "text/plain", "Invalid MP3 file");
      }
    },
    handleUploadMp3);

  server.on(
    "/upload_jpg", HTTP_POST, []() {
      server.send(200, "text/plain", "OK");
    },
    handleUploadJpg);

  // --- ENDPOINT HAPUS FILE MP3 (HANYA .mp3) ---
  server.on("/delete", HTTP_DELETE, []() {
    if (!server.hasArg("file")) {
      server.send(400, "text/plain", "File name missing");
      return;
    }

    String base = sanitize_basename(server.arg("file"));
    if (!is_mp3_filename(base)) {
      server.send(400, "text/plain", "Only .mp3 files can be deleted");
      return;
    }

    String filename = "/" + base;
    if (LittleFS.exists(filename)) {
      LittleFS.remove(filename);
      Serial.println("[WEB] File deleted: " + filename);
      server.send(200, "text/plain", "File Deleted");
    } else {
      server.send(404, "text/plain", "File not found");
    }
  });

  Serial.println("[WEB] Routing Server HTTP Disiapkan.");
}

// ==========================================
// FUNGSI KONTROL ON-DEMAND (Saklar)
// ==========================================
void start_web_server() {
  if (!is_web_server_running) {
    server.begin();
    is_web_server_running = true;
    Serial.println("[WEB] Server HTTP DIAKTIFKAN!");
  }
}

void stop_web_server() {
  if (is_web_server_running) {
    server.stop();
    is_web_server_running = false;
    Serial.println("[WEB] Server HTTP DIMATIKAN!");
  }
}

// ==========================================
// LOOP WEB SERVER
// ==========================================
void web_server_loop() {
  // Hanya proses jika server sedang status "Running" (Mencegah Crash ESP32)
  if (is_web_server_running) {
    server.handleClient();
  }
}
