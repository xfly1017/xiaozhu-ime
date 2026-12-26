import hashlib
import shutil
from pathlib import Path

source = Path(__file__).resolve().parents[1] / "app/build/outputs/apk/release/app-release.apk"
target = Path(r"D:\apk\apk\focus-ime-latest.apk")
target.parent.mkdir(parents=True, exist_ok=True)
shutil.copy2(source, target)
source_hash = hashlib.sha256(source.read_bytes()).hexdigest()
target_hash = hashlib.sha256(target.read_bytes()).hexdigest()
assert source_hash == target_hash
print(target)
print(target_hash)
