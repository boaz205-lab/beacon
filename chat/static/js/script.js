// Extract URL params
const urlParams = new URLSearchParams(window.location.search);
const userName = urlParams.get('name') || 'Anonymous';
const roomCode = urlParams.get('room') || 'LOBBY';

const messagesDiv = document.getElementById('messages');
let lastText = '';
let loading = false;
let cryptoKey = null;

// --- E2EE: Key Derivation ---
// Derives a unique AES-256 key from the Room Code. 
// Everyone in the same room derives the exact same key.
async function initEncryption() {
    const enc = new TextEncoder();
    const keyMaterial = await crypto.subtle.importKey(
        "raw", enc.encode(roomCode), "PBKDF2", false, ["deriveKey"]
    );
    cryptoKey = await crypto.subtle.deriveKey(
        { name: "PBKDF2", salt: enc.encode("BEACON_SALT"), iterations: 100000, hash: "SHA-256" },
        keyMaterial,
        { name: "AES-GCM", length: 256 },
        false, ["encrypt", "decrypt"]
    );
}

// --- E2EE: Encryption ---
async function encryptMessage(text) {
    const enc = new TextEncoder();
    const iv = crypto.getRandomValues(new Uint8Array(12)); // Random 12-byte IV
    const encrypted = await crypto.subtle.encrypt(
        { name: "AES-GCM", iv: iv }, cryptoKey, enc.encode(text)
    );
    
    // Combine IV + Ciphertext and convert to Base64
    const combined = new Uint8Array(iv.length + encrypted.byteLength);
    combined.set(iv);
    combined.set(new Uint8Array(encrypted), iv.length);
    return btoa(String.fromCharCode(...combined));
}

// --- E2EE: Decryption ---
async function decryptMessage(base64Data) {
    try {
        const binary = atob(base64Data);
        const bytes = new Uint8Array(binary.length);
        for (let i = 0; i < binary.length; i++) bytes[i] = binary.charCodeAt(i);
        
        const iv = bytes.slice(0, 12);
        const ciphertext = bytes.slice(12);
        
        const decrypted = await crypto.subtle.decrypt(
            { name: "AES-GCM", iv: iv }, cryptoKey, ciphertext
        );
        return new TextDecoder().decode(decrypted);
    } catch (e) {
        return "[Decryption Error]";
    }
}

// --- Chat Logic ---
async function refreshChat() {
    if (loading) return;
    loading = true;
    try {
        const res = await fetch(`/chat_${roomCode}.txt?t=${Date.now()}`, { cache: 'no-store' });
        if (res.status === 404) { lastText = ''; return; }
        if (!res.ok) throw new Error('HTTP ' + res.status);
        
        const data = await res.text();
        if (data === lastText) return;
        lastText = data;

        const divs = [];
        for (const line of data.split('\n')) {
            if (line.trim() === '') continue;
            const msgDiv = document.createElement('div');
            msgDiv.className = 'msg';
            
            // Format: [Name]: Base64Ciphertext
            if (line.includes(']: ')) {
                const nameEnd = line.indexOf(']: ');
                const name = line.substring(1, nameEnd);
                const encryptedPayload = line.substring(nameEnd + 3);
                
                // Decrypt locally
                const decryptedText = await decryptMessage(encryptedPayload);
                
                // SAFE RENDERING: We use textContent to prevent XSS, even after decryption
                const nameSpan = document.createElement('span');
                nameSpan.className = 'name';
                nameSpan.textContent = name + ': ';
                
                const textSpan = document.createElement('span');
                textSpan.textContent = decryptedText;
                
                msgDiv.appendChild(nameSpan);
                msgDiv.appendChild(textSpan);
            } else {
                msgDiv.textContent = line;
            }
            divs.push(msgDiv);
        }
        
        messagesDiv.replaceChildren(...divs);
        messagesDiv.scrollTop = messagesDiv.scrollHeight;
    } catch (err) {
        console.error('Could not load messages:', err);
    } finally {
        loading = false;
    }
}

async function sendMessage() {
    const input = document.getElementById('msgInput');
    const text = input.value.trim();
    if (!text) return;

    try {
        // Encrypt the text BEFORE sending to the C++ server
        const encryptedPayload = await encryptMessage(text);
        const formattedMessage = `[${userName}]: ${encryptedPayload}`;

        const res = await fetch(`/chat_${roomCode}.txt`, {
            method: 'POST',
            headers: { 'X-Beacon': '1' },
            body: formattedMessage
        });
        
        if (res.status === 429) return alert('Too many messages! Please slow down.');
        if (res.status === 413) return alert('Message is too long.');
        if (!res.ok) throw new Error('HTTP ' + res.status);
        
        input.value = '';
        refreshChat();
    } catch (err) {
        console.error('Could not send message:', err);
        alert('Message not sent. Please try again.');
    }
}

// Event Listeners
document.getElementById('sendBtn').addEventListener('click', sendMessage);
document.getElementById('msgInput').addEventListener('keydown', e => {
    if (e.key === 'Enter') sendMessage();
});

// Initialize encryption, then start polling
initEncryption().then(() => {
    setInterval(refreshChat, 1500);
    refreshChat();
});