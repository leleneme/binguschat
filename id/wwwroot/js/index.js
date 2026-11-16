// Copyright (c) 2026 leleneme
// SPDX-License-Identifier: MPL-2.0

(function () {
  const text = document.currentScript.dataset

  function setupConfirmations() {
    if (!('showPopover' in HTMLElement.prototype)) return

    const popover = document.createElement('div')
    popover.id = 'action-confirmation'
    popover.popover = 'auto'
    popover.setAttribute('role', 'dialog')
    popover.setAttribute('aria-labelledby', 'confirmation-label')
    const label = document.createElement('span')
    label.id = 'confirmation-label'
    const cancel = document.createElement('button')
    cancel.type = 'button'
    cancel.textContent = '×'
    cancel.setAttribute('aria-label', text.cancel)
    cancel.title = text.cancel
    const confirm = document.createElement('button')
    confirm.type = 'button'
    confirm.textContent = '✓'
    confirm.setAttribute('aria-label', text.confirm)
    confirm.title = text.confirm
    popover.append(label, cancel, confirm)
    document.body.append(popover)
    let pending

    popover.addEventListener('beforetoggle', event => {
      if (event.newState === 'closed') {
        pending?.button.setAttribute('aria-expanded', 'false')
        pending = undefined
      }
    })
    function dismiss() {
      const button = pending?.button
      popover.hidePopover()
      button?.focus({ preventScroll: true })
    }
    cancel.addEventListener('click', dismiss)
    popover.addEventListener('keydown', event => {
      if (event.key === 'Escape') {
        event.preventDefault()
        dismiss()
      }
    })
    confirm.addEventListener('click', () => {
      const action = pending
      popover.hidePopover()
      action?.submit()
    })
    window.addEventListener('resize', () => popover.hidePopover())
    window.addEventListener('scroll', () => popover.hidePopover(), true)

    document.querySelectorAll('form[data-confirm]').forEach(form => {
      let approved = false
      const button = form.querySelector('button[type="submit"]')
      button.setAttribute('aria-haspopup', 'dialog')
      button.setAttribute('aria-controls', popover.id)
      button.setAttribute('aria-expanded', 'false')
      form.addEventListener('submit', event => {
        if (approved) return
        event.preventDefault()
        popover.hidePopover()
        const submitter = event.submitter || button
        pending = {
          button: submitter,
          submit() {
            approved = true
            try { form.requestSubmit(submitter) }
            finally { approved = false }
          }
        }
        label.textContent = form.dataset.confirm
        submitter.setAttribute('aria-expanded', 'true')
        popover.showPopover()
        const anchor = submitter.getBoundingClientRect()
        const box = popover.getBoundingClientRect()
        const top = anchor.top >= box.height + 14 ? anchor.top - box.height - 6 : anchor.bottom + 6
        popover.style.left = Math.max(8, Math.min(anchor.right - box.width, innerWidth - box.width - 8)) + 'px'
        popover.style.top = Math.max(8, Math.min(top, innerHeight - box.height - 8)) + 'px'
        cancel.focus({ preventScroll: true })
      })
    })
  }
  setupConfirmations()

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
