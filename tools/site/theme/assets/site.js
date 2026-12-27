// The pictures open large, and the chapters move the video.
const box = document.createElement('dialog');
box.className = 'zoomed';
box.setAttribute('aria-label', 'Large picture');
document.body.append(box);
box.addEventListener('click', () => box.close());

for (const link of document.querySelectorAll('a.zoom')) {
    link.addEventListener('click', event => {
        if (event.ctrlKey || event.metaKey || event.shiftKey) return;
        event.preventDefault();
        const picture = document.createElement('img');
        picture.src = link.href;
        picture.alt = link.querySelector('img').alt;
        box.replaceChildren(picture);
        box.showModal();
    });
}

const video = document.querySelector('.film video');
for (const chapter of document.querySelectorAll('.chapters button')) {
    chapter.addEventListener('click', () => {
        video.currentTime = Number(chapter.dataset.at);
        video.play();
        video.scrollIntoView({ block: 'center', behavior: 'smooth' });
    });
}
if (video) {
    const chapters = [...document.querySelectorAll('.chapters button')];
    video.addEventListener('timeupdate', () => {
        const now = chapters.findLast(chapter => Number(chapter.dataset.at) <= video.currentTime);
        for (const chapter of chapters) chapter.setAttribute('aria-pressed', String(chapter === now));
    });
}
