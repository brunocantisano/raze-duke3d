"""Testa a busca de personagens com um MongoDB local, um S3 local e a AWS real.

Uso: python teste.py <personagens-online-teste> <mongod> <servidor.pem> <ca.pem>
servidor.pem tem certificado e chave; ca.pem é outro certificado qualquer, que o
mongod exige mas não usa aqui (no Windows ele recusa o mesmo nos dois papéis). Requer pymongo.
"""
import datetime
import functools
import http.server
import pathlib
import subprocess
import sys
import tempfile
import threading
import time

import pymongo

EXE, MONGOD, PEM, CA = sys.argv[1:]
BASE = pathlib.Path(tempfile.mkdtemp())
DEF = 'model "exemplo/boneco.glb"\n{\n  scale 1.0\n}\n'
GLB = b"glTF" + bytes(range(256)) * 400
falhas = 0


class S3Local(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *a):
        pass


def ini(mongo="", s3="", url="mongodb://127.0.0.1:27017/"):
    return (f"[mongo]\nurl = {url}\n{mongo}\n[s3]\naccess_key_id = AKIAIOSFODNN7EXAMPLE\n"
            f"secret_access_key = exemplo/exemplo+exemplo\n{s3}\n")


LOCAL = "endpoint = http://127.0.0.1:9000"


def caso(nome, conteudo, resultado, *esperado, arquivo="personagens-online.ini", codificacao="utf-8", proibido=()):
    global falhas
    pasta = BASE / nome
    pasta.mkdir()
    if conteudo is not None:
        (pasta / arquivo).write_bytes(conteudo.encode(codificacao))
    saida = subprocess.run([EXE, pasta.as_posix() + "/"], capture_output=True, text=True, timeout=60).stdout.strip()
    log = (pasta / "personagens-online.log").read_text(encoding="utf-8")
    ok = saida == resultado and all(e in log for e in esperado) and not any(p in log for p in proibido)
    if ok and resultado == "OK" and conteudo and LOCAL in conteudo:
        ok = (pasta / "personagens-online/arquivos/exemplo/boneco.glb").read_bytes() == GLB
    falhas += not ok
    print("ok    " if ok else "FALHOU", nome)
    if not ok:
        print(saida, log, sep="\n")


def abrir_mongod(porta, *extra):
    dados = BASE / f"db{porta}"
    dados.mkdir()
    return subprocess.Popen([MONGOD, "--dbpath", str(dados), "--port", str(porta), "--bind_ip", "127.0.0.1", *extra],
                            stdout=open(BASE / f"mongod{porta}.log", "w"))


def gravar(porta, **opcoes):
    cliente = pymongo.MongoClient("127.0.0.1", porta, serverSelectionTimeoutMS=30000, **opcoes)
    try:
        cliente.test.personagensDef.insert_one({"_id": "personagens.def", "content": DEF, "updatedAt": datetime.datetime.now(datetime.timezone.utc)})
    except pymongo.errors.PyMongoError:
        print((BASE / f"mongod{porta}.log").read_text(encoding="utf-8")[-3000:])
        raise
    return cliente


raiz = BASE / "s3"
(raiz / "custom-duke/personagens/exemplo").mkdir(parents=True)
(raiz / "custom-duke/personagens/exemplo/boneco.glb").write_bytes(GLB)
(raiz / "custom-duke/exemplo").mkdir()
(raiz / "custom-duke/exemplo/boneco.glb").write_bytes(GLB)
servidor = http.server.ThreadingHTTPServer(("127.0.0.1", 9000), functools.partial(S3Local, directory=str(raiz)))
threading.Thread(target=servidor.serve_forever, daemon=True).start()

processos = [abrir_mongod(27017), abrir_mongod(27019, "--tlsMode", "requireTLS", "--tlsCertificateKeyFile", PEM, "--tlsCAFile", CA,
                                              "--tlsAllowConnectionsWithoutCertificates")]
try:
    simples = gravar(27017)
    gravar(27019, tls=True, tlsAllowInvalidCertificates=True)
    simples.test.outronome.insert_one({"nome": "boneco", "texto": DEF})

    caso("sem-ini", None, "SEM PERSONAGENS", "desligado: não há personagens-online.ini")
    caso("sem-url", ini(url=""), "SEM PERSONAGENS", "ERRO: falta a url")
    caso("normal", ini(s3=LOCAL), "OK", "exemplo/boneco.glb: baixado", "0 com falha")
    caso("exemplo-antigo", ini("banco = customduke\ncolecao = personagens\ncampo = conteudo", LOCAL), "OK", "test.personagensDef")
    caso("raiz-do-bucket", ini(s3=LOCAL + "\nprefixo = /"), "OK", "custom-duke/\n", "0 com falha")
    caso("ini-txt", ini(s3=LOCAL), "OK", "AVISO: usando a configuração", arquivo="personagens-online.ini.txt")
    caso("exemplo-preenchido", ini(s3=LOCAL), "OK", arquivo="personagens-online.exemplo.ini")
    caso("utf16", ini(s3=LOCAL), "OK", "0 com falha", codificacao="utf-16")
    caso("pasta com acentuação", ini(s3=LOCAL), "OK", "0 com falha")
    caso("campo-diferente", ini("colecao = outronome", LOCAL), "OK", "usando 'texto'")
    caso("colecao-errada", ini("colecao = nada"), "SEM PERSONAGENS", "outronome", "bancos:")
    # Domínio de testes público dos drivers do MongoDB: o SRV aponta para localhost:27017.
    caso("srv", ini(s3=LOCAL, url="mongodb+srv://test1.test.build.10gen.cc/?tls=false"), "OK", "0 com falha")
    caso("tls", ini(s3=LOCAL, url="mongodb://127.0.0.1:27019/?tls=true&tlsAllowInvalidCertificates=true"), "OK", "0 com falha")
    caso("senha-com-arroba", ini(url="mongodb://a:segredo@parte@127.0.0.1/"), "SEM PERSONAGENS", "%40", proibido=["parte"])
    # A AWS real reconhece o pedido e só recusa a chave, que é de exemplo.
    caso("aws", ini(), "OK", "us-east-1.amazonaws.com/personagens/", "InvalidAccessKeyId")
finally:
    for p in processos:
        p.kill()
sys.exit(falhas != 0)
