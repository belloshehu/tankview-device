import { render } from 'preact';
import './styles/app.css';
import { initPreferencesListeners } from './stores/preferencesStore';
import { initMonitoringUiListeners } from './stores/monitoringUiStore';
import { App } from './app/App';

initPreferencesListeners();
initMonitoringUiListeners();

const root = document.getElementById('app');
if (root) {
  render(<App />, root);
}
