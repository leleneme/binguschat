// Copyright (c) 2026 leleneme
// SPDX-License-Identifier: MPL-2.0

(function () {
  document.querySelector('#logout-form')?.addEventListener('submit', event => {
    if (!window.confirm('Are you sure you want to log out?')) {
      event.preventDefault()
    }
  })

  document.querySelectorAll('input[type="password"]').forEach(input => {
    const field = document.createElement('div')
    field.className = 'password-field'
    input.before(field)
    field.append(input)

    const button = document.createElement('button')
    button.type = 'button'
    button.textContent = 'Show'
    button.classList.add('toggle-password')
    button.setAttribute('aria-label', 'Show ' + (input.labels[0]?.textContent.trim() || 'password'))
    button.setAttribute('aria-pressed', 'false')
    button.setAttribute('aria-controls', input.id)
    field.append(button)

    button.addEventListener('click', () => {
      const visible = input.type === 'password'
      input.type = visible ? 'text' : 'password'
      button.textContent = visible ? 'Hide' : 'Show'
      button.setAttribute('aria-pressed', String(visible))
    })
  })
})()
