// Copyright (c) 2026 leleneme
// SPDX-License-Identifier: MPL-2.0

(() => {
    const text = document.currentScript.dataset;
    if (!window.location.hash) return;

    const parameters = new URLSearchParams(window.location.hash.slice(1));
    const email = parameters.get('email');
    const code = parameters.get('code');
    // Clear credentials from the address bar before submitting the ordinary verification form.
    window.history.replaceState(null, '', window.location.pathname + window.location.search);
    const form = document.querySelector('#verification-form');

    if (!email || email.length > 254 || !/^[0-9]{8}$/.test(code || '')) {
        const status = document.createElement('p');
        status.textContent = text.invalid;
        status.setAttribute('role', 'alert');
        form.before(status);
        return;
    }

    form.elements.namedItem('Input.Email').value = email;
    form.elements.namedItem('Input.Code').value = code;
    document.querySelector('[name="Resend.Email"]').value = email;
    form.requestSubmit();
})();
