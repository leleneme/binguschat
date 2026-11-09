// Copyright (c) 2026 leleneme
// SPDX-License-Identifier: MPL-2.0

(() => {
    const form = document.querySelector('#avatar-form');
    const Cropper = window.Cropper?.Cropper;
    if (!form || !Cropper || !window.DataTransfer) return;

    const fileInput = document.querySelector('#avatar-file');
    const editor = document.querySelector('#avatar-editor');
    const container = document.querySelector('#cropper-container');
    const status = document.querySelector('#avatar-status');
    let cropper;
    let url;
    let selectionNumber = 0;
    let prepared = false;
    let busy = false;

    fileInput.addEventListener('change', () => {
        selectionNumber++;
        const currentSelection = selectionNumber;
        prepared = false;
        cropper = undefined;
        container.replaceChildren();
        editor.hidden = true;
        status.textContent = '';
        if (url) URL.revokeObjectURL(url);
        const file = fileInput.files[0];
        if (!file) return;
        if (!['image/png', 'image/jpeg', 'image/webp'].includes(file.type) || file.size > 5 * 1024 * 1024) {
            status.textContent = 'Choose a PNG, JPEG or WebP image of at most 5 MiB.';
            fileInput.value = '';
            return;
        }

        const image = new Image();
        image.alt = 'Image to crop for your avatar';
        image.width = 500;
        image.height = 500;
        image.onload = () => {
            if (currentSelection !== selectionNumber) return;
            if (image.naturalWidth * image.naturalHeight > 16000000) {
                status.textContent = 'Choose an image of at most 16 megapixels.';
                fileInput.value = '';
                return;
            }
            editor.hidden = false;
            container.append(image);
            cropper = new Cropper(image, { container });
            const selection = cropper.getCropperSelection();
            selection.keyboard = true;
            selection.aspectRatio = 1;
            selection.initialAspectRatio = 1;
            selection.$reset();
        };
        image.onerror = () => {
            if (currentSelection !== selectionNumber) return;
            status.textContent = 'The browser could not open this image.';
            fileInput.value = '';
        };
        url = URL.createObjectURL(file);
        image.src = url;
    });

    document.querySelector('#zoom-in').addEventListener('click', () => cropper?.getCropperImage().$zoom(0.1));
    document.querySelector('#zoom-out').addEventListener('click', () => cropper?.getCropperImage().$zoom(-0.1));
    document.querySelector('#rotate').addEventListener('click', () => cropper?.getCropperImage().$rotate('90deg'));

    form.addEventListener('submit', async event => {
        if (prepared) return;
        if (!cropper) {
            // The normal form still supports an already-square image without the editor.
            return;
        }
        event.preventDefault();
        if (busy) return;
        busy = true;
        fileInput.disabled = true;
        const currentSelection = selectionNumber;
        status.textContent = 'Preparing your avatar…';
        try {
            const canvas = await cropper.getCropperSelection().$toCanvas({
                width: 500,
                height: 500,
                beforeDraw(context) { context.imageSmoothingEnabled = false; }
            });
            // PNG avoids a lossy intermediate; the server encodes the final lossless WebP.
            const blob = await new Promise(resolve => canvas.toBlob(resolve, 'image/png'));
            if (!blob) throw new Error('Encoding failed');
            if (currentSelection !== selectionNumber) return;
            const transfer = new DataTransfer();
            transfer.items.add(new File([blob], 'avatar.png', { type: 'image/png' }));
            fileInput.files = transfer.files;
            fileInput.disabled = false;
            prepared = true;
            form.requestSubmit();
        } catch {
            status.textContent = 'Could not prepare the avatar. Try choosing the image again.';
        } finally {
            busy = false;
            fileInput.disabled = false;
        }
    });
})();
