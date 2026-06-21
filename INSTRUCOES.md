# Guia de Instalação e Funcionamento no Nintendo Switch

Este guia explica como compilar os metadados necessários, organizar a estrutura de pastas no cartão SD do Switch e colocar o sysmodule **sys-usbredir** (`420000000000FF00`) para funcionar.

---

## 1. Gerar o arquivo de metadados (`main.npdm`)

O Atmosphere precisa de um arquivo de metadados chamado `main.npdm` para registrar os serviços e as permissões do sysmodule no console.

No terminal do seu ambiente de desenvolvimento do Switch (onde a ferramenta `npdmtool` do devkitPro está disponível), execute o seguinte comando na raiz do projeto:

```bash
npdmtool sys-usbredir.json main.npdm
```

Isso gerará o arquivo `main.npdm` necessário para a inicialização do sysmodule.

---

## 2. Estrutura de Pastas do Cartão SD

Copie os arquivos compilados para o cartão SD do seu Switch seguindo a estrutura de pastas abaixo:

```text
[Raiz do Cartão SD (sdmc:/)]
 ├── atmosphere/
 │     └── contents/
 │           └── 420000000000FF00/
 │                 └── exefs/
 │                       ├── main          <-- Renomeie 'sys-usbredir.nso' para 'main' (sem extensão)
 │                       └── main.npdm     <-- Arquivo gerado no passo 1
 └── config/
       └── usbredir/
             └── config.ini                <-- Copie do arquivo 'config.ini' da raiz do projeto
```

> [!IMPORTANT]
> O arquivo executável `sys-usbredir.nso` **deve** ser renomeado para exatamente `main` (sem extensão `.nso` ou `.elf`) dentro da pasta `exefs`.

---

## 3. Configuração do `config.ini`

Abra o arquivo `config/usbredir/config.ini` no seu cartão SD e ajuste as configurações:

* **Fallback no Cartão SD**:
  Se `fallback_on_failure` for `true`, o sysmodule tentará ler o cartão SD do Switch caso o HD externo/USB não esteja conectado.
* **Logs via UDP (Rede)**:
  Configure o seu IP local e uma porta de escuta para receber os logs em tempo real na tela do seu computador:
  ```ini
  debug_ip = 192.168.1.109  # Substitua pelo IP do seu PC (seu IP: 192.168.1.109)
  debug_port = 5000
  ```
  Para escutar os logs no seu computador:
  * **No Windows (PowerShell)**:
    Execute o script fornecido na raiz do projeto:
    ```powershell
    .\listen_logs.ps1
    ```
    *(Caso receba um erro de permissão de execução, execute `Set-ExecutionPolicy -Scope Process -ExecutionPolicy Bypass` antes no PowerShell)*
  * **No Windows/Linux/macOS (com Python)**:
    ```bash
    python listen_logs.py
    ```
  * **No Linux/macOS ou Git Bash (com Netcat)**:
    ```bash
    nc -lu 5000
    ```
* **Logs em Arquivo**:
  O sysmodule salvará o histórico de logs diretamente no cartão SD em:
  `sdmc:/config/usbredir/logs/log.txt`
  *(Caso as pastas não existam ou falhem, o log será salvo automaticamente como fallback na raiz do SD em `sdmc:/log_usbredir.txt`)*

---

## 4. Inicialização e Funcionamento

1. Coloque o cartão SD de volta no Nintendo Switch.
2. Ligue ou reinicie o console iniciando o **Atmosphere CFW**.
3. Como o Title ID inicia com a faixa reservada `42` (`420000000000FF00`), o Atmosphere carregará o sysmodule em segundo plano **automaticamente durante o boot**.

### Como desativar temporariamente o Sysmodule:
* Adicione um arquivo vazio chamado `disabled` na pasta raiz do sysmodule no SD:
  `sdmc:/atmosphere/contents/420000000000FF00/disabled`
* Ou utilize um gerenciador de sysmodules diretamente no Switch, como o **Tesla Menu** (com overlay `ovl-sysmodules`) ou através do menu do **Hekate**.
