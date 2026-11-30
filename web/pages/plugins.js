const pluginStatus = document.getElementById('plugins-status');
loadPlugins('settings', null, (plugins) => {
  pluginStatus.textContent = plugins.length ? '' : 'No plugins available. Check the Plugin System setting on the reader.';
}).then((loaded) => {
  if (!loaded) pluginStatus.textContent = 'Could not load plugins.';
});
