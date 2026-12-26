"""Review the actual management UI with the staged decoder before UAC install."""
import sys
from pathlib import Path
import focus_sync,mature_learning_sync
if (focus_sync.ROOT/'management-window.json').exists():raise RuntimeError('Close the existing management window before staged review')
runtime=Path(__file__).resolve().parents[1]/'build-mature-production/bin/resources/share/mature/runtime'
mature_learning_sync.installed_runtime=lambda:runtime
sys.argv=[sys.argv[0],'--page','sync']
import file_page_web
file_page_web.run()
