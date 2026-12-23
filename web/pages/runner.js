(async () => {
  if (typeof loadPlugins === 'function' && await loadPlugins(null)) return;
  document.getElementById('runner-status').textContent = 'Plugin runner failed to load. Retrying...';
  setTimeout(() => location.reload(), 10000);
})();
