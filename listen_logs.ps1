# Script para escutar os logs UDP do Nintendo Switch na porta 5000
$Port = 5000

# Garante que o terminal consegue exibir caracteres UTF-8 corretamente
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8

$UdpClient = New-Object System.Net.Sockets.UdpClient($Port)
$Sender = New-Object System.Net.IPEndPoint([System.Net.IPAddress]::Any, 0)

Write-Host "=============================================" -ForegroundColor Green
Write-Host "  Escutando logs UDP na porta $Port..." -ForegroundColor Green
Write-Host "  Pressione Ctrl+C para encerrar." -ForegroundColor Green
Write-Host "=============================================" -ForegroundColor Green

try {
    while ($true) {
        $Bytes = $UdpClient.Receive([ref]$Sender)
        $Message = [System.Text.Encoding]::UTF8.GetString($Bytes)
        # Remove eventuais quebras de linha duplicadas no final da mensagem
        Write-Host $Message -NoNewline
    }
}
catch {
    Write-Host "`nErro: $_" -ForegroundColor Red
}
finally {
    $UdpClient.Close()
    Write-Host "`nConexão encerrada." -ForegroundColor Yellow
}
