// Copyright (c) 2026 leleneme
// SPDX-License-Identifier: MPL-2.0

(() => {
    const text = document.currentScript.dataset;
    const form = document.querySelector('#avatar-form');
    const Cropper = window.Cropper?.Cropper;
    if (!form || !Cropper || !window.DataTransfer) return;

    const fileInput = document.querySelector('#avatar-file');
    const editor = document.querySelector('#avatar-editor');
    const container = document.querySelector('#cropper-container');
    const status = document.querySelector('#avatar-status');
    let cropper;
    let resizeObserver;
    let url;
    let selectionNumber = 0;
    let prepared = false;
    let busy = false;

    fileInput.addEventListener('change', () => {
        selectionNumber++;
        const currentSelection = selectionNumber;
        prepared = false;
        cropper = undefined;
        resizeObserver?.disconnect();
        resizeObserver = undefined;
        container.replaceChildren();
        editor.hidden = true;
        status.textContent = '';
        if (url) URL.revokeObjectURL(url);
        const file = fileInput.files[0];
        if (!file) return;
        if (!['image/png', 'image/jpeg', 'image/webp'].includes(file.type) || file.size > 5 * 1024 * 1024) {
            status.textContent = text.fileInvalid;
            fileInput.value = '';
            return;
        }

        const image = new Image();
        image.alt = text.cropAlt;
        image.onload = async () => {
            if (currentSelection !== selectionNumber) return;
            if (image.naturalWidth * image.naturalHeight > 16000000) {
                status.textContent = text.imageTooLarge;
                fileInput.value = '';
                return;
            }
            editor.hidden = false;
            container.append(image);
            try {
                const instance = new Cropper(image, { container });
                const canvas = instance.getCropperCanvas();
                const cropperImage = instance.getCropperImage();
                const selection = instance.getCropperSelection();
                cropperImage.rotatable = false;
                cropperImage.scalable = false;
                cropperImage.skewable = false;
                cropperImage.translatable = false;
                selection.keyboard = true;
                selection.zoomable = false;
                selection.precise = true;
                selection.aspectRatio = 1;

                await cropperImage.$ready();
                if (currentSelection !== selectionNumber) return;

                const fit = () => {
                    cropperImage.$center('contain');
                    const bounds = canvas.getBoundingClientRect();
                    const picture = cropperImage.getBoundingClientRect();
                    selection.minInset = [
                        picture.top - bounds.top,
                        bounds.right - picture.right,
                        bounds.bottom - picture.bottom,
                        picture.left - bounds.left
                    ].map(value => `${Math.max(0, value)}px`).join(' ');
                    const size = Math.min(picture.width, picture.height);
                    selection.$change(
                        picture.left - bounds.left + (picture.width - size) / 2,
                        picture.top - bounds.top + (picture.height - size) / 2,
                        size, size
                    );
                };
                fit();
                cropper = instance;
                resizeObserver = new ResizeObserver(fit);
                resizeObserver.observe(canvas);
            } catch {
                if (currentSelection !== selectionNumber) return;
                status.textContent = text.readFailed;
                editor.hidden = true;
                fileInput.value = '';
            }
        };
        image.onerror = () => {
            if (currentSelection !== selectionNumber) return;
            status.textContent = text.readFailed;
            fileInput.value = '';
        };
        url = URL.createObjectURL(file);
        image.src = url;
    });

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
        status.textContent = text.preparing;
        try {
            const canvas = await cropper.getCropperSelection().$toCanvas({
                width: 500,
                height: 500,
                beforeDraw(context) { context.imageSmoothingEnabled = false; }
            });
            // PNG avoids a lossy intermediate; the server encodes the final lossless WebP.
            const blob = await new Promise(resolve => canvas.toBlob(resolve, 'image/png'));
            if (!blob) throw new Error();
            if (currentSelection !== selectionNumber) return;
            const transfer = new DataTransfer();
            transfer.items.add(new File([blob], 'avatar.png', { type: 'image/png' }));
            fileInput.files = transfer.files;
            fileInput.disabled = false;
            prepared = true;
            form.requestSubmit();
        } catch {
            status.textContent = text.prepareFailed;
        } finally {
            busy = false;
            fileInput.disabled = false;
        }
    });
})();
