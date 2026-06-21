import socket
import sys

PORT = 5000

# Setup socket
sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
try:
    sock.bind(('0.0.0.0', PORT))
except Exception as e:
    print(f"Erro ao iniciar o servidor UDP: {e}")
    sys.exit(1)

print("=============================================")
print(f"  Escutando logs UDP na porta {PORT}...")
print("  Pressione Ctrl+C para encerrar.")
print("=============================================")

try:
    while True:
        data, addr = sock.recvfrom(4096)
        try:
            message = data.decode('utf-8')
        except UnicodeDecodeError:
            message = data.decode('latin-1', errors='replace')
        sys.stdout.write(message)
        sys.stdout.flush()
except KeyboardInterrupt:
    print("\nEncerrando receptor de logs...")
finally:
    sock.close()
