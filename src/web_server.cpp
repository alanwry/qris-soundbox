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

// ==========================================
// DESAIN HTML ROOT (QRIS - TEMA BIRU)
// ==========================================
const char html_qris[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>QRIS Sound Box - Image Upload</title>
    <script src="https://cdn.jsdelivr.net/npm/sweetalert2@11"></script>
    <style>
        body { font-family: 'Segoe UI', Tahoma, Geneva, Verdana, sans-serif; background-color: #f0f2f5; margin: 0; padding: 20px; color: #333; }
        .container { max-width: 100%; width: 400px; margin: 0 auto; background: white; border-radius: 12px; box-shadow: 0 4px 15px rgba(0,0,0,0.1); padding: 25px; box-sizing: border-box; border-top: 6px solid #1a73e8; }
        h2 { text-align: center; color: #1a73e8; margin-top: 0; margin-bottom: 20px;}
        .box { border: 2px dashed #cbd5e1; border-radius: 10px; padding: 20px; text-align: center; margin-bottom: 20px; background: #f8fafc; }
        .box p.desc { font-size: 13px; color: #64748b; margin-top: 0; margin-bottom: 20px; line-height: 1.4;}
        
        /* Desain Custom Tombol Upload */
        .file-wrapper { position: relative; overflow: hidden; display: block; margin-bottom: 10px; }
        .file-wrapper input[type=file] { font-size: 100px; position: absolute; left: 0; top: 0; opacity: 0; cursor: pointer; height: 100%; width: 100%; }
        .custom-file-btn { background: #f0f4f8; border: 2px solid #1a73e8; color: #1a73e8; padding: 12px 20px; border-radius: 8px; font-weight: bold; display: block; transition: 0.3s; }
        .file-wrapper:hover .custom-file-btn { background: #e2e8f0; }
        .file-name { font-size: 13px; color: #475569; word-break: break-all; margin-bottom: 20px; font-weight: 500;}
        
        .btn { background: #1a73e8; color: white; border: none; padding: 14px; width: 100%; border-radius: 8px; font-size: 16px; font-weight: bold; cursor: pointer; transition: background 0.3s; }
        .btn:hover { background: #1557b0; }
        .footer { text-align: center; margin-top: 20px; font-size: 12px; color: #94a3b8; }
        
        /* Modifikasi Ukuran Pop Up SweetAlert2 agar mungil & rapi */
        .swal2-popup { font-size: 0.85rem !important; width: 300px !important; border-radius: 12px !important; padding: 20px 15px 15px 15px !important;}
        .swal2-title { font-size: 18px !important; margin: 10px 0 5px 0 !important; }
        .swal2-html-container { font-size: 14px !important; margin: 0.5em 1em 0.3em !important; }
    </style>
</head>
<body>
    <div class="container">
        <h2>🖼️ Upload QRIS</h2>
        
        <div class="box">
            <p class="desc">Upload your QR Code image. The system will automatically resize and fit it to full screen while preserving original proportions.</p>
            
            <div class="file-wrapper">
                <span class="custom-file-btn">📂 Choose QRIS Image...</span>
                <input type="file" id="imgFile" accept="image/*" onchange="document.getElementById('fileName').innerText = this.files[0] ? this.files[0].name : 'No file chosen';">
            </div>
            <div class="file-name" id="fileName">No file chosen</div>
            
            <button class="btn" onclick="uploadFile('imgFile', '/upload_jpg', 5.0)">Upload Now</button>
        </div>

        <div class="footer">&copy; 2026 Copyright - QRIS Sound Box Project</div>
    </div>

    <script>
        function uploadFile(inputId, url, maxMb) {
            const fileInput = document.getElementById(inputId);
            if (fileInput.files.length === 0) {
                Swal.fire('Oops!', 'Please select an image file first!', 'warning');
                return;
            }
            
            const file = fileInput.files[0];
            if (file.size > (maxMb * 1024 * 1024)) {
                Swal.fire('Failed!', `Maximum size is ${maxMb} MB!`, 'error');
                return;
            }

            Swal.fire({
                title: 'Processing Screen...',
                text: 'Fitting image size to LCD...',
                allowOutsideClick: false,
                didOpen: () => { Swal.showLoading() }
            });

            // KUNCI FIT SCREEN & KETAJAMAN MAKSIMAL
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

                    // Auto-crop margin putih / kosong di sekeliling gambar QRIS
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
                        if (found) {
                            minX = fMinX;
                            minY = fMinY;
                            maxX = fMaxX;
                            maxY = fMaxY;
                        }
                    } catch (e) {}

                    const cropW = maxX - minX + 1;
                    const cropH = maxY - minY + 1;

                    const canvas = document.createElement('canvas');
                    const ctx = canvas.getContext('2d');

                    // Resolusi Penuh Layar TFT
                    const TFT_WIDTH = 240; 
                    const TFT_HEIGHT = 320;
                    const QUIET_ZONE = 4;
                    
                    canvas.width = TFT_WIDTH;
                    canvas.height = TFT_HEIGHT;

                    // Beri background putih murni untuk quiet-zone & letterboxing
                    ctx.fillStyle = "#FFFFFF";
                    ctx.fillRect(0, 0, TFT_WIDTH, TFT_HEIGHT);

                    // Hitung aspek rasio agar hasil crop maksimal & pas di tengah
                    const availW = TFT_WIDTH - (QUIET_ZONE * 2);
                    const availH = TFT_HEIGHT - (QUIET_ZONE * 2);
                    const ratio = Math.min(availW / cropW, availH / cropH);
                    const w = Math.round(cropW * ratio);
                    const h = Math.round(cropH * ratio);
                    const x = Math.round((TFT_WIDTH - w) / 2);
                    const y = Math.round((TFT_HEIGHT - h) / 2);

                    // Tajam tanpa blur agar modul QR terlihat jelas oleh kamera
                    ctx.imageSmoothingEnabled = false;
                    ctx.webkitImageSmoothingEnabled = false;
                    ctx.mozImageSmoothingEnabled = false;

                    ctx.drawImage(srcCanvas, minX, minY, cropW, cropH, x, y, w, h);

                    // Konversi ke JPG dengan Kualitas Maksimal 100% (1.0)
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
                if(response.ok) {
                    Swal.fire({
                        icon: 'success',
                        title: 'Success!',
                        text: 'File successfully saved.',
                        showConfirmButton: false,
                         timer: 2000 // Hilang otomatis dalam 2 detik
                    });
                    fileInput.value = ''; 
                    document.getElementById('fileName').innerText = 'No file chosen';
                } else {
                    Swal.fire('Failed!', 'A system error occurred.', 'error');
                }
            }).catch(error => {
                Swal.fire('Error!', 'Connection lost.', 'error');
            });
        }
    </script>
</body>
</html>
)rawliteral";

// ==========================================
// DESAIN HTML AUDIO (MP3 - TEMA HIJAU)
// ==========================================
const char html_audio[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>QRIS Sound Box - Audio Upload</title>
    <script src="https://cdn.jsdelivr.net/npm/sweetalert2@11"></script>
    <style>
        body { font-family: 'Segoe UI', Tahoma, Geneva, Verdana, sans-serif; background-color: #f0f2f5; margin: 0; padding: 20px; color: #333; }
        .container { max-width: 100%; width: 400px; margin: 0 auto; background: white; border-radius: 12px; box-shadow: 0 4px 15px rgba(0,0,0,0.1); padding: 25px; box-sizing: border-box; border-top: 6px solid #28a745; }
        h2 { text-align: center; color: #28a745; margin-top: 0; margin-bottom: 20px;}
        .box { border: 2px dashed #a3cfbb; border-radius: 10px; padding: 20px; text-align: center; margin-bottom: 20px; background: #f8fafc; }
        .box p.desc { font-size: 13px; color: #64748b; margin-top: 0; margin-bottom: 20px; line-height: 1.4;}
        
        /* Desain Custom Tombol Upload */
        .file-wrapper { position: relative; overflow: hidden; display: block; margin-bottom: 10px; }
        .file-wrapper input[type=file] { font-size: 100px; position: absolute; left: 0; top: 0; opacity: 0; cursor: pointer; height: 100%; width: 100%; }
        .custom-file-btn { background: #f0fdf4; border: 2px solid #28a745; color: #28a745; padding: 12px 20px; border-radius: 8px; font-weight: bold; display: block; transition: 0.3s; }
        .file-wrapper:hover .custom-file-btn { background: #dcfce7; }
        .file-name { font-size: 13px; color: #475569; word-break: break-all; margin-bottom: 20px; font-weight: 500;}
        
        .btn { background: #28a745; color: white; border: none; padding: 14px; width: 100%; border-radius: 8px; font-size: 16px; font-weight: bold; cursor: pointer; transition: background 0.3s; }
        .btn:hover { background: #1e7e34; }
        .footer { text-align: center; margin-top: 20px; font-size: 12px; color: #94a3b8; }
        
        /* Tabel MP3 Minimalis */
        table { width:100%; border-collapse: collapse; margin-top:10px; font-size:13px; text-align:left;} 
        th, td { padding:10px; border-bottom:1px solid #e2e8f0; color: #475569;} 
        th { background-color:#28a745; color:white; border-radius: 4px 4px 0 0;}
        
        /* Tombol Delete Modern */
        .btn-delete { background-color: #ef4444; color: white; border: none; padding: 6px 12px; border-radius: 6px; cursor: pointer; font-size: 12px; font-weight: bold; transition: background-color 0.2s; }
        .btn-delete:hover { background-color: #dc2626; }
        
        /* Modifikasi Ukuran Pop Up SweetAlert2 agar mungil & rapi */
        .swal2-popup { font-size: 0.85rem !important; width: 300px !important; border-radius: 12px !important; padding: 20px 15px 15px 15px !important;}
        .swal2-title { font-size: 18px !important; margin: 10px 0 5px 0 !important; }
        .swal2-html-container { font-size: 14px !important; margin: 0.5em 1em 0.3em !important; }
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

    <script>
        function loadFileList() {
            fetch('/api/mp3_list')
            .then(response => response.text())
            .then(html => { document.getElementById('tableBox').innerHTML = html; })
            .catch(err => console.error('Error:', err));
        }
        
        window.onload = loadFileList;

        // --- FUNGSI DELETE FILE MENGGUNAKAN SWEETALERT ---
        function deleteFile(fileName) {
            Swal.fire({
                title: 'Delete File?',
                text: "Are you sure you want to delete " + fileName + "?",
                icon: 'warning',
                showCancelButton: true,
                confirmButtonColor: '#ef4444',
                cancelButtonColor: '#64748b',
                confirmButtonText: 'Yes, Delete!',
                cancelButtonText: 'Cancel'
            }).then((result) => {
                if (result.isConfirmed) {
                    fetch('/delete?file=' + encodeURIComponent(fileName), { method: 'DELETE' })
                    .then(response => {
                        if (response.ok) {
                            Swal.fire({
                                  icon: 'success',
                                  title: 'Deleted!',
                                  text: 'File successfully deleted.',
                                  showConfirmButton: false,
                                  timer: 1500 // Hilang otomatis lebih cepat (1.5 detik)
                            });
                            loadFileList(); // Refresh tabel otomatis tanpa reload page
                        } else {
                            Swal.fire('Failed!', 'Failed to delete file.', 'error');
                        }
                    }).catch(error => {
                        Swal.fire('Error!', 'Connection lost.', 'error');
                    });
                }
            });
        }

        function uploadFile(inputId, url, maxMb) {
            const fileInput = document.getElementById(inputId);
            if (fileInput.files.length === 0) {
                Swal.fire('Oops!', 'Please select an audio file first!', 'warning');
                return;
            }
            
            const file = fileInput.files[0];
            if (file.size > (maxMb * 1024 * 1024)) {
                Swal.fire('Failed!', `Maximum size is ${maxMb * 1000} KB!`, 'error');
                return;
            }

            const formData = new FormData();
            formData.append('file', file);

            Swal.fire({
                title: 'Uploading...',
                allowOutsideClick: false,
                didOpen: () => { Swal.showLoading() }
            });

            fetch(url, { method: 'POST', body: formData })
            .then(response => {
                if(response.ok) {
                    Swal.fire({
                          icon: 'success',
                          title: 'Success!',
                          text: 'File successfully saved.',
                          showConfirmButton: false,
                          timer: 2000 // Hilang otomatis dalam 2 detik
                    });
                    fileInput.value = ''; 
                    document.getElementById('fileName').innerText = 'No file chosen';
                    loadFileList(); // Refresh tabel otomatis
                } else {
                    Swal.fire('Failed!', 'A system error occurred.', 'error');
                }
            }).catch(error => {
                Swal.fire('Error!', 'Connection lost.', 'error');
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
    if (fname.endsWith(".mp3") || fname.endsWith(".MP3")) {
      hasMp3 = true;
      float mb = (float)file.size() / (1024.0 * 1024.0);

      html += "<tr><td>/" + fname + "</td><td>" + String(mb, 3) + "</td>";
      html += "<td><button class=\"btn-delete\" onclick=\"deleteFile('" + fname + "')\">Delete</button></td></tr>";
    }
    file = root.openNextFile();
  }

  if (!hasMp3) html += "<tr><td colspan='3' style='text-align:center; padding:15px;'>No audio files found</td></tr>";
  html += "</table>";

  server.send(200, "text/html", html);
}

// ==========================================
// HANDLE UPLOAD FILE (MURNI LOGIKA ASLI ANDA)
// ==========================================
void handleFileUpload() {
  HTTPUpload& upload = server.upload();

  if (upload.status == UPLOAD_FILE_START) {
    String filename = upload.filename;
    if (!filename.startsWith("/")) filename = "/" + filename;

    if (LittleFS.exists(filename)) {
      LittleFS.remove(filename);
    }

    fsUploadFile = LittleFS.open(filename, "w");

  } else if (upload.status == UPLOAD_FILE_WRITE) {
    if (fsUploadFile) {
      fsUploadFile.write(upload.buf, upload.currentSize);
    }
  } else if (upload.status == UPLOAD_FILE_END) {
    if (fsUploadFile) {
      fsUploadFile.close();

      Serial.printf("[WEB] Upload Selesai. Ukuran: %u bytes\n", upload.totalSize);
      delay(150);  // Jeda bawaan asli Anda

      // KEMBALIKAN BUNYI BUZZER KETIKA SUKSES UPLOAD
      play_upload_sound();

      // Pemicu LCD bawaan asli Anda
      if (upload.filename.endsWith(".jpg")) {
        ui_state = 0;
        force_redraw = true;
        last_ui_state = -1;
      }
    }
  }
}

// ==========================================
// INISIALISASI ROUTING (Dipanggil Sekali di Awal)
// ==========================================
void init_web_server() {
  // Mendaftarkan Rute-rute Endpoint
  server.on("/", HTTP_GET, []() {
    server.send(200, "text/html", html_qris);
  });

  server.on("/audio", HTTP_GET, []() {
    server.send(200, "text/html", html_audio);
  });

  server.on("/api/mp3_list", HTTP_GET, handleMp3List);

  server.on(
    "/upload_mp3", HTTP_POST, []() {
      server.send(200, "text/plain", "OK");
    },
    handleFileUpload);

  server.on(
    "/upload_jpg", HTTP_POST, []() {
      server.send(200, "text/plain", "OK");
    },
    handleFileUpload);

  // --- ENDPOINT BARU: HAPUS FILE MP3 ---
  server.on("/delete", HTTP_DELETE, []() {
    if (!server.hasArg("file")) {
      server.send(400, "text/plain", "File name missing");
      return;
    }

    String filename = server.arg("file");
    if (!filename.startsWith("/")) {
      filename = "/" + filename;
    }

    if (LittleFS.exists(filename)) {
      LittleFS.remove(filename);
      Serial.println("[WEB] File deleted: " + filename);
      server.send(200, "text/plain", "File Deleted");
    } else {
      server.send(404, "text/plain", "File not found");
    }
  });

  Serial.println("[WEB] Routing Server HTTP Disiapkan.");
  // Perhatikan: server.begin() DIHILANGKAN dari sini!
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
