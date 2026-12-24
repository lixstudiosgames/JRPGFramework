# -*- coding: utf-8 -*-
"""As abas do Muscle Dome: falam por SSH com o servidor do ranking.

O endereço e as consultas NÃO moram aqui (o repositório é público): vêm da chave
"server" do studio.config.json, que fica fora do git. Sem ela, a aba não aparece.

    "server": {
        "hosts": ["usuario@endereco", "usuario@endereco-de-fora"],
        "dir":   "pasta do docker compose no servidor",
        "query": "caminho, neste PC, do studio.php (as consultas)"
    }

A aba Ondas online (PackLink) usa o build_pack.py que mora ao lado do studio.php:
as regras das ondas, o simulador e a assinatura são dele, aqui só se chama.

Ler: o studio.php vai pela entrada do SSH e responde em JSON. Agir: o admin.php
que já está no servidor. Nada é instalado lá.
"""

import base64
import hashlib
import json
import os
import re
import shlex
import subprocess
import sys
import threading

SSH_ERROR = 255          # o código do ssh quando ele nem conectou
HEALTH_MARK = "@@SAUDE"
ID_RE = re.compile(r"[0-9]{1,18}", re.ASCII)
NAME_RE = re.compile(r"[0-9A-Za-zÀ-ÖØ-öø-ÿ _-]{3,12}")
ACTIONS = ("approve", "hide", "ban", "unban", "done", "rename")

API = "docker compose exec -T md-api php "
HEALTH = (
    "; echo; echo " + HEALTH_MARK +
    "; docker compose ps -a --format '{{.Service}}|{{.State}}|{{.Health}}|{{.Status}}'"
    "; echo \"disk|$(df -P . | tail -n 1 | awk '{print $4\"|\"$5}')\""
    "; echo \"backup|$(stat -c %Y $(ls -1t backups/*.sql.gz | head -n 1))\""
)


class ServerError(Exception):
    pass


class ServerLink:
    def __init__(self, config):
        cfg = config if isinstance(config, dict) else {}
        self.hosts = [h for h in cfg.get("hosts") or [] if isinstance(h, str) and h and not h.startswith("-")]
        self.folder = cfg.get("dir") or ""
        self.query = cfg.get("query") or ""

    @property
    def configured(self):
        return bool(self.hosts and self.folder and self.query)

    def _ssh(self, command, stdin=b""):
        """Roda no servidor. Tenta os endereços na ordem e passa a começar pelo que respondeu."""
        if not self.configured:
            raise ServerError("servidor não configurado no studio.config.json")
        remote = "cd %s && { %s; }" % (shlex.quote(self.folder), command)
        # É sempre a mesma máquina: a chave dela é conferida pelo primeiro endereço, seja qual for o caminho
        alias = self.hosts[0].split("@")[-1]
        last = ""
        for host in list(self.hosts):
            try:
                done = subprocess.run(
                    ["ssh", "-o", "BatchMode=yes", "-o", "ConnectTimeout=6", "-o", "HostKeyAlias=" + alias, host, remote],
                    input=stdin, capture_output=True, timeout=40,
                    creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
            except FileNotFoundError:
                raise ServerError("o comando ssh não existe neste PC")
            except subprocess.TimeoutExpired:
                last = "o servidor demorou demais para responder"
                continue
            out = done.stdout.decode("utf-8", "replace")
            err = done.stderr.decode("utf-8", "replace").strip()
            if done.returncode != SSH_ERROR:
                self.hosts = [host] + [h for h in self.hosts if h != host]
                return done.returncode, out, err
            last = err.splitlines()[-1] if err else "sem conexão"
        raise ServerError("não consegui conectar no servidor: " + last)

    def _query(self, args, extra=""):
        try:
            with open(self.query, "rb") as f:
                script = f.read()
        except OSError as e:
            raise ServerError("não li o arquivo de consultas: %s" % e)
        return self._ssh(API + "-- " + args + extra, script)

    def overview(self):
        """Os dados e a saúde dos containers. Com a API fora do ar, data = None e a saúde ainda vem."""
        _code, out, err = self._query("all", HEALTH)
        text, _, tail = out.partition(HEALTH_MARK)
        health = {"services": [], "diskFreeKb": None, "diskUsed": None, "backupAt": None}
        for line in tail.splitlines():
            p = line.strip().split("|")
            if p[0] == "disk" and len(p) == 3 and p[1].isdigit():
                health["diskFreeKb"], health["diskUsed"] = int(p[1]), p[2]
            elif p[0] == "backup" and len(p) == 2:
                health["backupAt"] = int(p[1]) if p[1].isdigit() else None
            elif len(p) == 4:
                health["services"].append({"name": p[0], "state": p[1], "health": p[2], "status": p[3]})
        try:
            data = json.loads(text)
        except ValueError:
            data = None
        return {"data": data, "error": None if data else (err or "a API não respondeu"), "health": health}

    def detail(self, kind, item):
        if kind not in ("run", "message") or not ID_RE.fullmatch(item):
            raise ServerError("pedido inválido")
        code, out, err = self._query("%s %s" % (kind, item))
        if code != 0:
            raise ServerError(err or "falhou")
        return json.loads(out)

    def action(self, name, item, new_name=None):
        if name not in ACTIONS or not ID_RE.fullmatch(item):
            raise ServerError("ação inválida")
        command = API + "bin/admin.php %s %s" % (name, item)
        if name == "rename":
            new_name = (new_name or "").strip()
            if not NAME_RE.fullmatch(new_name):
                raise ServerError("nome inválido: de 3 a 12 letras latinas, números, espaço, - ou _")
            # Em base64: o acento atravessa o Windows, o SSH e o shell sem se perder, e nada no nome vira comando
            command += ' "$(echo %s | base64 -d)"' % base64.b64encode(new_name.encode("utf-8")).decode("ascii")
        code, out, err = self._ssh(command)
        if code != 0:
            raise ServerError(err or out.strip() or "falhou")
        return out.strip().splitlines()[0] if out.strip() else "feito"

    def packs(self):
        """Os pacotes de ondas que estão no servidor: {packs: [{number, at, sha}], current: {versão do jogo: número}}."""
        code, out, err = self._query("packs")
        try:
            return json.loads(out)
        except ValueError:
            raise ServerError(err or out.strip() or "a API não respondeu (código %d)" % code)

    def send_pack(self, number, raw):
        """Copia um pacote. Ele só ganha o nome final depois de chegar inteiro, e nunca passa por cima de outro."""
        sha = hashlib.sha256(raw).hexdigest()
        command = ("f=packs/%d.json; t=packs/.%d.tmp; if [ ! -e $f ]; then cat > $t"
                   " && [ \"$(sha256sum < $t | cut -c1-64)\" = %s ] && chmod 644 $t && mv -n $t $f; fi; sha256sum < $f | cut -c1-64"
                   % (number, number, sha))
        _code, out, err = self._ssh(command, raw)
        if out.strip() != sha:
            raise ServerError("o pacote %d não chegou inteiro, ou já existe outro com esse número no servidor. %s" % (number, err))


KEY_RE = re.compile(r"[a-z0-9_]{1,64}", re.ASCII)
COURSES = ("beginner", "expert", "master", "boss", "infinity")


class PackLink:
    """As ondas que o jogo baixa: o rascunho e os pacotes ficam neste PC, e publicar copia o pacote para o servidor."""

    def __init__(self, server):
        self.server = server
        self.tool = os.path.join(os.path.dirname(server.query), "build_pack.py")
        self.packs_dir = os.path.join(os.path.dirname(os.path.dirname(server.query)), "packs")
        self.busy = threading.Lock()     # gravar o rascunho no meio de um publicar misturaria os dois

    @property
    def configured(self):
        return self.server.configured and os.path.isfile(self.tool)

    def _argv(self, *args):
        return [sys.executable, "-u", self.tool] + [str(a) for a in args]

    def _tool(self, *args, stdin=b""):
        try:
            done = subprocess.run(self._argv(*args), input=stdin, capture_output=True, timeout=120,
                                  env=dict(os.environ, PYTHONIOENCODING="utf-8"),
                                  creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        except (OSError, subprocess.TimeoutExpired) as e:
            raise ServerError("o build_pack.py não rodou: %s" % e)
        if done.returncode != 0:
            raise ServerError(done.stderr.decode("utf-8", "replace").strip()[-2000:] or "o build_pack.py falhou")
        return json.loads(done.stdout.decode("utf-8"))

    def _stream(self, job, *args):
        proc = subprocess.Popen(self._argv(*args), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL,
                                text=True, encoding="utf-8", errors="replace", bufsize=1,
                                env=dict(os.environ, PYTHONIOENCODING="utf-8"),
                                creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        for line in proc.stdout:
            job.append(line)
        return proc.wait()

    def overview(self):
        """O rascunho, o que está no ar e todos os pacotes. Sem servidor, remote = None e ainda dá para editar."""
        draft = self._tool("ler")
        packs = {p["number"]: dict(p, local=True) for p in draft.pop("packs")}
        remote, error = None, None
        try:
            remote = self.server.packs()
        except ServerError as e:
            error = str(e)
        for p in (remote or {}).get("packs", []):
            mine = packs.setdefault(p["number"], {"number": p["number"], "at": p["at"], "games": [], "local": False})
            mine["remote"] = "same" if mine.get("sha", p["sha"]) == p["sha"] else "different"
        current = (remote or {}).get("current") or {}
        # Com mais de uma versão do jogo no ar, a comparação é com o pacote mais novo; offline, com o último deste PC
        on_air = max([n for n in current.values() if n] or ([] if remote else [n for n, p in packs.items() if p["local"]]), default=None)
        live = self._tool("ler", on_air) if on_air and packs.get(on_air, {}).get("local") else None
        return {"draft": draft, "live": live, "liveNumber": on_air, "current": current, "online": remote is not None,
                "packs": sorted(packs.values(), key=lambda p: -p["number"]), "error": error}

    def read(self, number):
        return self._tool("ler", int(number))

    def measure(self, key):
        if not KEY_RE.fullmatch(key):
            raise ServerError("inimigo inválido")
        return self._tool("medir", key)

    def save(self, body):
        if not self.busy.acquire(blocking=False):
            raise ServerError("espere terminar o que está rodando")
        try:
            return self._tool("gravar", stdin=json.dumps(body).encode("utf-8"))
        finally:
            self.busy.release()

    def run(self, action, arg):
        """O trabalho com log ao vivo: devolve a função que o studio.py roda em segundo plano."""
        if action == "simulate" and arg in COURSES:
            work = lambda job: self._stream(job, "conferir", "--curso", arg)
        elif action == "publish" and not arg:
            work = self._publish
        elif action in ("restore", "send") and ID_RE.fullmatch(arg):
            work = lambda job: getattr(self, "_" + action)(job, int(arg))
        else:
            raise ServerError("ação inválida")

        def locked(job):
            with self.busy:
                try:
                    return work(job)
                except ServerError as e:
                    job.append("\nERRO: %s\n" % e)
                    return 1
        return locked

    def _ready(self, job):
        """Antes de criar um pacote: o servidor responde, e a numeração daqui é a mesma de lá."""
        job.append("Consultando o servidor...\n")
        remote = self.server.packs()
        mine = {p["number"]: p["sha"] for p in self._tool("ler")["packs"]}
        other = [str(p["number"]) for p in remote["packs"] if mine.get(p["number"]) != p["sha"]]
        if other:
            raise ServerError("o servidor tem pacote que não está neste PC, ou está diferente: %s. Copie de lá para %s antes de publicar."
                              % (", ".join(other), self.packs_dir))
        if not remote["current"]:
            raise ServerError("o servidor não disse quais versões do jogo aceita")
        return remote

    def _publish(self, job):
        remote = self._ready(job)
        packs = {p["number"]: p for p in self._tool("ler")["packs"]}
        if all(n in packs and not packs[n]["changed"] for n in remote["current"].values()):
            raise ServerError("o rascunho está igual ao que já está no ar: nada para publicar")
        return self._create_and_send(job, "publicar", *remote["current"])

    def _restore(self, job, number):
        self._ready(job)
        return self._create_and_send(job, "voltar", number)

    def _create_and_send(self, job, *args):
        code = self._stream(job, *args)
        if code != 0:
            return code
        return self._send(job, self._tool("ler")["packs"][0]["number"])

    def _send(self, job, number):
        job.append("\nEnviando o pacote %d...\n" % number)
        try:
            with open(os.path.join(self.packs_dir, "%d.json" % number), "rb") as f:
                raw = f.read()
        except OSError as e:
            raise ServerError("não li o pacote: %s" % e)
        self.server.send_pack(number, raw)
        current = self.server.packs()["current"]
        for version, n in current.items():
            job.append("Jogo %s: vale o pacote %s\n" % (version, n))
        if number not in current.values():
            raise ServerError("o pacote %d chegou, mas o servidor continua usando outro" % number)
        job.append("NO AR. Quem abrir o jogo a partir de agora (até 20 segundos) baixa o pacote %d.\n" % number)
        return 0
