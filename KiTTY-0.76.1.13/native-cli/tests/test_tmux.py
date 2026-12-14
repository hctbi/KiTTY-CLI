"""Verify tmux integration arguments with a fake CLI; do not touch the user's server."""
import json
import os
import pty
import select
import subprocess
import tempfile
import time
from pathlib import Path

binary=Path(__file__).resolve().parents[1]/'kitty-cli'
condition='#{m/r:^(kty|kitty-cli)$,#{pane_current_command}}'
for binding,should_bind in [
    ('bind-key -T root C-j select-pane -D',True),
    ('bind-key    -T root    C-j    select-pane -D',True),
    ('bind-key -T root C-j display-message custom',False),
    ('bind-key -T root C-j if-shell -F '+condition+' "send-keys C-j" "select-pane -D"',False),
]:
    with tempfile.TemporaryDirectory() as tmp:
        directory=Path(tmp)
        executable=directory/'tmux'
        executable.write_text('''#!/usr/bin/env python3
import json,os,sys
with open(os.environ['KTY_TMUX_LOG'],'a') as log:
    log.write(json.dumps(sys.argv[1:])+'\\n')
if sys.argv[1]=='list-keys': print(os.environ['KTY_TMUX_BINDING'])
''')
        executable.chmod(0o755)
        log=directory/'calls.jsonl'
        master,slave=pty.openpty()
        proc=subprocess.Popen([str(binary)],stdin=slave,stdout=slave,stderr=slave,
            env=dict(os.environ,TERM='xterm',TMUX='fake-server',PATH=tmp+os.pathsep+os.environ['PATH'],
                     XDG_CONFIG_HOME=str(directory/'config'),KTY_TMUX_LOG=str(log),KTY_TMUX_BINDING=binding))
        os.close(slave)
        data=b''; deadline=time.monotonic()+5
        try:
            while b'Nova conex' not in data and time.monotonic()<deadline:
                ready,_,_=select.select([master],[],[],.1)
                if ready: data+=os.read(master,65536)
            assert b'Nova conex' in data,data
            os.write(master,b'\x1b')
            assert proc.wait(timeout=5)==0
            calls=[json.loads(line) for line in log.read_text().splitlines()]
            assert calls[0]==['list-keys','-T','root','C-j']
            assert len(calls)==(2 if should_bind else 1),calls
            if should_bind:
                assert calls[1]==['bind-key','-T','root','C-j','if-shell','-F',condition,
                                   'send-keys C-j','select-pane -D'],calls
        finally:
            if proc.poll() is None: proc.kill(); proc.wait()
            os.close(master)
print('OK: Ctrl+J entregue ao KiTTY no tmux, navegação externa e bindings personalizados preservados')
