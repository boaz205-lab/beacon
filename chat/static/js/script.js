const messagesDiv = document.getElementById('messages');
let lastText = '';
let loading = false;

async function refreshChat() {
    if (loading) return; // don't let slow polls overlap
    loading = true;
    try {
        const res = await fetch('/chat.txt', { cache: 'no-store' });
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
                div.textContent = line;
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

    try {
        const res = await fetch('/send_msg', {
            method: 'POST',
            headers: { 'X-Beacon': '1' },
            body: text
        });
        if (res.status === 413) return alert('Message is too long.');
        if (!res.ok) throw new Error('HTTP ' + res.status);
        input.value = '';
        refreshChat();
    } catch (err) {
        console.error('Could not send message:', err);
        alert('Message not sent. Please try again.');
    }
}

setInterval(refreshChat, 1500);
refreshChat();
