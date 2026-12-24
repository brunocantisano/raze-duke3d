# Servidor local, só para este computador: o navegador não abre o jogo direto do
# disco (file://). A porta é sempre a mesma porque os saves ficam presos a ela.
param([int]$Porta = 8017, [switch]$SemNavegador)

$raiz = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot 'site'))
$tipos = @{ '.html' = 'text/html; charset=utf-8'; '.js' = 'text/javascript; charset=utf-8'; '.wasm' = 'application/wasm' }
$endereco = "http://localhost:$Porta/"

$servidor = New-Object Net.HttpListener
$servidor.Prefixes.Add($endereco)
try { $servidor.Start() }
catch {
	Write-Host "Nao foi possivel usar $endereco. O jogo ja esta aberto em outra janela?"
	Write-Host $_.Exception.Message
	exit 1
}

Write-Host "Jogo em $endereco"
Write-Host 'Deixe esta janela aberta enquanto joga. Feche para encerrar.'
if (-not $SemNavegador) { Start-Process $endereco }

while ($servidor.IsListening) {
	$pedido = $servidor.GetContext()
	$resposta = $pedido.Response
	try {
		$nome = [Uri]::UnescapeDataString($pedido.Request.Url.AbsolutePath).TrimStart('/')
		if ($nome -eq '') { $nome = 'index.html' }
		$arquivo = [IO.Path]::GetFullPath((Join-Path $raiz $nome))
		$dentro = $arquivo.StartsWith($raiz + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)
		if ($dentro -and [IO.File]::Exists($arquivo)) {
			$dados = [IO.File]::ReadAllBytes($arquivo)
			$tipo = $tipos[[IO.Path]::GetExtension($arquivo).ToLower()]
			if (-not $tipo) { $tipo = 'application/octet-stream' }
			$resposta.ContentType = $tipo
			$resposta.Headers.Add('Cache-Control', 'no-cache')
			$resposta.ContentLength64 = $dados.Length
			if ($pedido.Request.HttpMethod -ne 'HEAD') { $resposta.OutputStream.Write($dados, 0, $dados.Length) }
		}
		else { $resposta.StatusCode = 404 }
	}
	catch { Write-Host $_.Exception.Message }
	finally { try { $resposta.Close() } catch { } }
}
