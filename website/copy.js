const button = document.getElementById('copy')
const statusText = document.getElementById('status')
let timer
if (navigator.clipboard?.writeText) button.hidden = false
button.addEventListener('click', async () => {
  try {
    await navigator.clipboard.writeText(document.getElementById('command').textContent)
    statusText.textContent = button.dataset.success
  } catch {
    statusText.textContent = button.dataset.failure
  }
  clearTimeout(timer)
  timer = setTimeout(() => { statusText.textContent = '' }, 3500)
})
