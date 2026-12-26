// 1. Extract Name and Room Code from the URL (passed by index.html popup)
const urlParams = new URLSearchParams(window.location.search);
const userName = urlParams.get('name') || 'Anonymous';
const roomCode = urlParams.get('room') || 'LOBBY';

// Optional: Update the browser tab title to show the room
document.title = `ROOM Chat - Room ${roomCode}`;

const messagesDiv = document.getElementById('messages');
let lastText = '';
let loading = false;

async function refreshChat() {
    if (loading) return; // don't let slow polls overlap
    loading = true;
    try {
        // 2. Fetch the specific room's chat file
        const res = await fetch(`/chat_${roomCode}.txt?t=${Date.now()}`, { cache: 'no-store' });
        
        // If the room file doesn't exist yet (404), it's fine, just return empty
        if (res.status === 404) {
            lastText = '';
            return;
        }
        if (!res.ok) throw new Error('HTTP ' + res.status);
        
        const data = await res.text();
        if (data === lastText) return;
        lastText = data;

        const divs = data
            .split('\n')
            .filter(line => line.trim() !== '')
            .map(line => {
                const div = document.createElement('div');
                div.className = 'msg';
                div.textContent = line; // Safely renders text, prevents XSS
                return div;
            });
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

    // 3. Format the message with the user's name
    const formattedMessage = `[${userName}]: ${text}`;

    try {
        // 4. POST to the specific room's file
        const res = await fetch(`/chat_${roomCode}.txt`, {
            method: 'POST',
            headers: { 'X-Beacon': '1' },
            body: formattedMessage
        });
        if (res.status === 413) return alert('Message is too long.');
        if (res.status === 429) return alert('Slow down. Try again in a few seconds.');
        if (!res.ok) throw new Error('HTTP ' + res.status);
        
        input.value = '';
        refreshChat();
    } catch (err) {
        console.error('Could not send message:', err);
        alert('Message not sent. Please try again.');
    }
}

// Expose to global scope if your HTML uses inline onclick="sendMessage()"

document.getElementById('sendBtn').addEventListener('click', sendMessage);
document.getElementById('msgInput').addEventListener('keydown', e => {
    if (e.key === 'Enter') sendMessage();
});

setInterval(refreshChat, 1500);
refreshChat();