const video = document.getElementById('video');
const overlay = document.getElementById('overlay');
const captureCanvas = document.getElementById('captureCanvas');
const camIdleMsg = document.getElementById('camIdleMsg');
const scanLine = document.getElementById('scanLine');
const startCamBtn = document.getElementById('startCamBtn');
const captureBtn = document.getElementById('captureBtn');
const stopCamBtn = document.getElementById('stopCamBtn');
const processing = document.getElementById('processing');
const regProcessing = document.getElementById('regProcessing');
const regSuccess = document.getElementById('regSuccess');
const idleState = document.getElementById('idleState');
const recognizedState = document.getElementById('recognizedState');
const registerState = document.getElementById('registerState');
const resName = document.getElementById('resName');
const resAge = document.getElementById('resAge');
const resDept = document.getElementById('resDept');
const resConf = document.getElementById('resConf');
const userAvatar = document.getElementById('userAvatar');
const statusDot = document.getElementById('statusDot');
const statusText = document.getElementById('statusText');
let stream = null;
let lastCapture = null;
const BACKEND_URL = 'http://localhost:8080';
function log(msg, type = 'info') {
    const logOutput = document.getElementById('logOutput');
    const now = new Date();
    const ts = now.getHours().toString().padStart(2,'0') + ':' + now.getMinutes().toString().padStart(2,'0') + ':' + now.getSeconds().toString().padStart(2,'0');
    const line = document.createElement('div');
    line.className = 'log-line ' + type;
    line.textContent = '[' + ts + '] ' + msg;
    logOutput.appendChild(line);
    logOutput.parentElement.scrollTop = logOutput.parentElement.scrollHeight;
}
function setStatus(msg, color) {
    statusText.textContent = msg;
    statusDot.style.background = color || 'var(--accent2)';
    statusDot.style.boxShadow = '0 0 8px ' + (color || 'var(--accent2)');
}
async function startCamera() {
    try {
        log('Requesting camera access...');
        setStatus('CONNECTING CAMERA', 'var(--warn)');
        stream = await navigator.mediaDevices.getUserMedia({
            video: { width: { ideal: 640 }, height: { ideal: 480 }, facingMode: 'user' },
            audio: false
        });
        video.srcObject = stream;
        camIdleMsg.style.display = 'none';
        startCamBtn.disabled = true;
        captureBtn.disabled = false;
        stopCamBtn.disabled = false;
        setStatus('CAMERA ACTIVE');
        log('Camera feed started.', 'ok');
    } catch (err) {
        log('Camera error: ' + err.message, 'err');
        setStatus('CAMERA ERROR', 'var(--danger)');
        alert('Could not access camera.\nMake sure you have a webcam and browser permission is granted.');
    }
}
function stopCamera() {
    if (stream) {
        stream.getTracks().forEach(track => track.stop());
        stream = null;
    }
    video.srcObject = null;
    camIdleMsg.style.display = 'flex';
    startCamBtn.disabled = false;
    captureBtn.disabled = true;
    stopCamBtn.disabled = true;
    const ctx = overlay.getContext('2d');
    ctx.clearRect(0, 0, overlay.width, overlay.height);
    setStatus('CAMERA OFFLINE', 'var(--text-dim)');
    log('Camera stopped.');
}
async function captureAndRecognize() {
    if (!stream) { log('No active camera stream.', 'warn'); return; }
    log('Capturing frame...');
    captureCanvas.width = video.videoWidth || 640;
    captureCanvas.height = video.videoHeight || 480;
    const ctx = captureCanvas.getContext('2d');
    ctx.translate(captureCanvas.width, 0);
    ctx.scale(-1, 1);
    ctx.drawImage(video, 0, 0, captureCanvas.width, captureCanvas.height);
    ctx.setTransform(1, 0, 0, 1, 0, 0);
    const dataURL = captureCanvas.toDataURL('image/jpeg', 0.9);
    lastCapture = dataURL.split(',')[1];
    scanLine.classList.add('active');
    setTimeout(() => scanLine.classList.remove('active'), 2000);
    showState('processing');
    log('Sending image to recognition engine...');
    setStatus('PROCESSING...', 'var(--accent)');
    try {
        const response = await fetch(BACKEND_URL + '/recognize', {
            method: 'POST',
            headers: { 'Content-Type': 'application/json' },
            body: JSON.stringify({ image: lastCapture })
        });
        if (!response.ok) throw new Error('Server returned ' + response.status);
        const data = await response.json();
        handleRecognitionResult(data);
    } catch (err) {
        log('Backend error: ' + err.message, 'err');
        setStatus('BACKEND ERROR', 'var(--danger)');
        showState('idle');
        alert('Could not connect to backend.\nMake sure the C++ server is running on port 8080.\n\nError: ' + err.message);
    }
}
function handleRecognitionResult(data) {
    processing.style.display = 'none';
    if (data.status === 'recognized') {
        log('Identity matched: ' + data.name + ' (confidence: ' + data.confidence + '%)', 'ok');
        setStatus('IDENTITY VERIFIED', 'var(--accent2)');
        resName.textContent = data.name;
        resAge.textContent = data.age;
        resDept.textContent = data.dept;
        resConf.textContent = data.confidence + '%';
        userAvatar.textContent = data.name.charAt(0).toUpperCase();
        if (data.face_x !== undefined) drawFaceBox(data.face_x, data.face_y, data.face_w, data.face_h, '#00ff9d');
        showState('recognized');
    } else if (data.status === 'unknown') {
        log('Identity not found. Registration required.', 'warn');
        setStatus('UNKNOWN IDENTITY', 'var(--warn)');
        if (data.face_x !== undefined) drawFaceBox(data.face_x, data.face_y, data.face_w, data.face_h, '#ffaa00');
        showState('register');
    } else if (data.status === 'no_face') {
        log('No face detected. Try again.', 'warn');
        setStatus('NO FACE DETECTED', 'var(--warn)');
        showState('idle');
    } else {
        log('Unexpected response: ' + JSON.stringify(data), 'err');
        showState('idle');
    }
}
function drawFaceBox(x, y, w, h, color) {
    overlay.width = video.offsetWidth;
    overlay.height = video.offsetHeight;
    const scaleX = video.offsetWidth / (captureCanvas.width || 640);
    const scaleY = video.offsetHeight / (captureCanvas.height || 480);
    const mirroredX = (captureCanvas.width - x - w) * scaleX;
    const ctx = overlay.getContext('2d');
    ctx.clearRect(0, 0, overlay.width, overlay.height);
    ctx.strokeStyle = color;
    ctx.lineWidth = 2;
    ctx.shadowColor = color;
    ctx.shadowBlur = 10;
    ctx.strokeRect(mirroredX, y * scaleY, w * scaleX, h * scaleY);
}
async function registerUser() {
    const name = document.getElementById('regName').value.trim();
    const age = document.getElementById('regAge').value.trim();
    const dept = document.getElementById('regDept').value.trim();
    if (!name || !age || !dept) { log('Fill in all fields before registering.', 'warn'); return; }
    if (isNaN(age) || Number(age) < 1 || Number(age) > 120) { log('Enter a valid age (1-120).', 'warn'); return; }
    if (!lastCapture) { log('No captured image available. Capture again.', 'warn'); return; }
    log('Registering: ' + name + ', ' + age + ', ' + dept + '...');
    regProcessing.style.display = 'flex';
    document.getElementById('registerBtn').disabled = true;
    try {
        const response = await fetch(BACKEND_URL + '/register', {
            method: 'POST',
            headers: { 'Content-Type': 'application/json' },
            body: JSON.stringify({ image: lastCapture, name: name, age: parseInt(age), dept: dept })
        });
        if (!response.ok) throw new Error('Server returned ' + response.status);
        const data = await response.json();
        if (data.status === 'ok') {
            log('Registration successful for ' + name + '.', 'ok');
            regProcessing.style.display = 'none';
            regSuccess.style.display = 'block';
            setStatus('REGISTRATION COMPLETE', 'var(--accent2)');
            document.getElementById('regName').value = '';
            document.getElementById('regAge').value = '';
            document.getElementById('regDept').value = '';
            setTimeout(resetUI, 3000);
        } else {
            throw new Error(data.message || 'Registration failed');
        }
    } catch (err) {
        log('Registration error: ' + err.message, 'err');
        regProcessing.style.display = 'none';
        document.getElementById('registerBtn').disabled = false;
        alert('Registration failed: ' + err.message);
    }
}
function showState(state) {
    idleState.style.display = 'none';
    recognizedState.style.display = 'none';
    registerState.style.display = 'none';
    processing.style.display = 'none';
    switch (state) {
        case 'idle': idleState.style.display = 'block'; break;
        case 'processing': processing.style.display = 'flex'; break;
        case 'recognized': recognizedState.style.display = 'block'; break;
        case 'register': registerState.style.display = 'block'; break;
    }
}
function resetUI() {
    showState('idle');
    regSuccess.style.display = 'none';
    document.getElementById('registerBtn').disabled = false;
    setStatus('SYSTEM READY');
    log('Ready for next scan.');
    const ctx = overlay.getContext('2d');
    ctx.clearRect(0, 0, overlay.width, overlay.height);
}
log('FaceID system initialised.', 'info');
log('Backend target: ' + BACKEND_URL, 'info');
log('Click START CAMERA to begin.', 'info');