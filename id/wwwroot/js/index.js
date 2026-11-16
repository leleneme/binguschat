// Copyright (c) 2026 leleneme
// SPDX-License-Identifier: MPL-2.0

(function () {
  const text = document.currentScript.dataset

  document.querySelector('#logout-form')?.addEventListener('submit', event => {
    if (!window.confirm(text.logoutConfirm)) {
      event.preventDefault()
    }
  })

  document.querySelectorAll('input[type="password"]').forEach(input => {
    const field = document.createElement('span')
    input.before(field)
    field.append(input)

    const button = document.createElement('button')
    button.type = 'button'
    const label = input.labels[0]?.textContent.trim() || text.passwordLabel
    button.textContent = text.show
    button.setAttribute('aria-label', text.showLabel.replace('{0}', label))
    button.setAttribute('aria-pressed', 'false')
    button.setAttribute('aria-controls', input.id)
    field.append(button)

    button.addEventListener('click', () => {
      const visible = input.type === 'password'
      input.type = visible ? 'text' : 'password'
      button.textContent = visible ? text.hide : text.show
      button.setAttribute('aria-label', (visible ? text.hideLabel : text.showLabel).replace('{0}', label))
      button.setAttribute('aria-pressed', String(visible))
    })
  })
})()
