"""Optional structural test of the finished PE. Requires Python 3 and pefile."""
import sys
from pathlib import Path
import xml.etree.ElementTree as et
import pefile

path = Path(sys.argv[1] if len(sys.argv)>1 else 'out/WirelessTray.exe')
pe = pefile.PE(str(path))
assert pe.FILE_HEADER.Machine == 0x8664
assert pe.OPTIONAL_HEADER.Magic == 0x20b and pe.OPTIONAL_HEADER.Subsystem == 2
assert pe.OPTIONAL_HEADER.DllCharacteristics & 0x140 == 0x140
assert pe.OPTIONAL_HEADER.CheckSum == pe.generate_checksum()
assert not pe.get_warnings(), pe.get_warnings()
imports = {i.dll.decode('ascii').lower() for i in pe.DIRECTORY_ENTRY_IMPORT}
expected = {'advapi32.dll','bluetoothapis.dll','bthprops.cpl','cfgmgr32.dll','comctl32.dll',
           'gdi32.dll','hid.dll','kernel32.dll','msvcrt.dll','ole32.dll','setupapi.dll',
           'shcore.dll','shell32.dll','user32.dll','ws2_32.dll','ucrtbase.dll','bcrypt.dll','crypt32.dll','iphlpapi.dll'}
unknown = {n for n in imports - expected if not n.startswith('api-ms-win-')}
assert not unknown, unknown
resources = {}
for typ in pe.DIRECTORY_ENTRY_RESOURCE.entries:
    for name in typ.directory.entries:
        data = name.directory.entries[0].data.struct
        resources[typ.id,name.id] = pe.get_data(data.OffsetToData,data.Size)
for kind in [(3,1),(14,101),(16,1),(24,1),(5,102),(5,103),(5,104)]:
    assert kind in resources
for label in ('黄色阈值','红色阈值','读取间隔','自动启动','保存','取消','设备名称','移动设备','复制设备诊断'):
    assert label.encode('utf-16le') in resources[5,102]
assert '悬停面板显示名称'.encode('utf-16le') in resources[5,103]
assert '生成配对码'.encode('utf-16le') in resources[5,104]
manifest = et.fromstring(resources[24,1])
assert manifest.find('.//{*}requestedExecutionLevel').get('level')=='asInvoker'
assert manifest.find('.//{*}dpiAwareness').text=='PerMonitorV2'
print(f'PASS  x64 GUI   {path.stat().st_size} bytes   {len(imports)} Windows components   {len(resources)} resources')
