const modal = document.getElementById('login-modal');

// Show the join form instead of following chat links
document.querySelectorAll('[data-chat]').forEach(link => {
    link.addEventListener('click', event => {
        event.preventDefault();
        modal.style.display = 'flex';
    });
});

document.getElementById('login-form').addEventListener('submit', event => {
    event.preventDefault();

    const name = document.getElementById('username').value.trim();
    const room = document.getElementById('roomcode').value.trim().toUpperCase();
    if (!name || !room) {
        alert('Please enter both a name and a room code.');
        return;
    }

    modal.style.display = 'none';
    const chatUrl = `/chat?name=${encodeURIComponent(name)}&room=${encodeURIComponent(room)}`;
    const win = window.open(chatUrl, 'roomChat', 'popup,width=420,height=640');
    if (win) win.focus();
});