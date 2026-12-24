<div align="center">

# aphelio

**Real-time 3D & Relativistic Terminal Renderer in pure C++20**

Renderiza fractais 3D (**Mandelbulb**) e lentes gravitacionais de um **buraco negro de Schwarzschild** direto no terminal usando sub-pixels **Unicode Braille (2×4)**, cores **ANSI TrueColor 24-bit** e paralelização multithread na CPU — **zero dependências gráficas externas**.

![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?style=flat-square&logo=cplusplus&logoColor=white)
![CMake](https://img.shields.io/badge/CMake-3.16%2B-064F8C?style=flat-square&logo=cmake&logoColor=white)
![Platform](https://img.shields.io/badge/Platform-Linux%20%7C%20POSIX-FCC624?style=flat-square&logo=linux&logoColor=black)
![Dependencies](https://img.shields.io/badge/Graphics%20Deps-None-2EA44F?style=flat-square)
![Threading](https://img.shields.io/badge/CPU-Multithreaded-8A2BE2?style=flat-square)

<br>

<img src="assets/blackhole.gif" alt="aphelio — Buraco negro de Schwarzschild com lentes gravitacionais e disco de acreção em Unicode Braille" width="760">

</div>

---

## Galeria de Cenas

| Fractal 3D — Mandelbulb (`--scene mandelbulb`) | Cena SDF — Toro & Esfera (`--scene basic`) |
| :---: | :---: |
| <img src="assets/mandelbulb.gif" alt="Mandelbulb 3D renderizado em Unicode Braille" width="420"> | <img src="assets/basic.gif" alt="Toro e esfera com smooth union em Unicode Braille" width="420"> |
| *Distance Estimator* potência 8, *orbit trap* e *ambient occlusion* | Primitivas SDF combinadas com *polynomial smooth union* |

*(Todos os GIFs acima foram capturados diretamente da saída ANSI TrueColor + Braille do binário `./build/aphelio`.)*

---

## Arquitetura

```mermaid
flowchart LR
    A[TerminalInput<br/>termios raw] --> B[OrbitCamera<br/>yaw / pitch / dist]
    B --> C[ThreadPool<br/>chunks de 4 linhas]
    C --> D1[BlackHole<br/>RK4 Schwarzschild]
    C --> D2[Mandelbulb<br/>Distance Estimator]
    C --> D3[Basic SDF<br/>Torus + Sphere]
    D1 --> E[Framebuffer<br/>Double Buffer RGB]
    D2 --> E
    D3 --> E
    E --> F[TerminalRenderer<br/>Braille 2x4 + ANSI]
    F --> G[stdout<br/>1 write por frame]
```

---

## A Matemática por Trás do Renderizador

### 1. Empacotamento Unicode Braille (2×4) em UTF-8

Cada caractere do bloco Unicode Braille (`U+2800` a `U+28FF`) representa uma matriz **2×4** de sub-pixels (8 bits), quadruplicando a resolução horizontal/vertical útil em relação a caracteres ASCII comuns:

```text
col 0   col 1
bit 0   bit 3   (0x01, 0x08)   linha 0
bit 1   bit 4   (0x02, 0x10)   linha 1
bit 2   bit 5   (0x04, 0x20)   linha 2
bit 6   bit 7   (0x40, 0x80)   linha 3
```

Para cada célula 2×4, a luminância percebida (Rec. 709) de cada sub-pixel é calculada como:

$$L = 0.2126\,R + 0.7152\,G + 0.0722\,B$$

- Sub-pixels com $L \ge \text{limiar}$ acendem o bit correspondente e contribuem para a cor `fg` (frente).
- Os demais definem a cor `bg` (fundo).
- O codepoint `0x2800 | mask` é codificado **diretamente em 3 bytes UTF-8** (sem `locale` ou `wstring`):

```text
byte 0 = 0xE2
byte 1 = 0xA0 | (mask >> 6)
byte 2 = 0x80 | (mask & 0x3F)
```

Códigos ANSI TrueColor (`\x1b[38;2;R;G;Bm` / `\x1b[48;2;R;G;Bm`) só são emitidos quando a cor muda em relação à célula anterior, e o frame inteiro vai em um único `write()` no `stdout` para eliminar *flickering*.

---

### 2. Signed Distance Fields (SDFs) & Raymarching

Em vez de malhas de triângulos, a geometria é definida por funções $f(\vec{p})$ que retornam a distância até a superfície mais próxima (negativa dentro do objeto, zero na casca, positiva fora).

- **Esfera** de raio $r$:
  $$d_{\text{sphere}}(\vec{p}) = \|\vec{p}\| - r$$
- **Toro** (raio maior $R$, tubo $r$):
  $$d_{\text{torus}}(\vec{p}) = \sqrt{\left(\sqrt{p_x^2 + p_z^2} - R\right)^2 + p_y^2} - r$$
- **União suave polinomial** (*smooth minimum*, fator $k$):
  $$h = \operatorname{clamp}\!\left(\frac{1}{2} + \frac{d_2 - d_1}{2k},\, 0,\, 1\right), \qquad d = \operatorname{lerp}(d_2, d_1, h) - k\,h(1-h)$$

A cada passo do *raymarching*, avançamos exatamente a distância segura retornada por $f(\vec{p})$:

$$\vec{p}_{n+1} = \vec{p}_n + f(\vec{p}_n)\,\hat{d}$$

As normais da superfície são estimadas via **diferenças finitas centrais**:

$$\vec{n}(\vec{p}) = \operatorname{normalize}\!\begin{pmatrix} f(\vec{p} + \varepsilon \hat{x}) - f(\vec{p} - \varepsilon \hat{x}) \\ f(\vec{p} + \varepsilon \hat{y}) - f(\vec{p} - \varepsilon \hat{y}) \\ f(\vec{p} + \varepsilon \hat{z}) - f(\vec{p} - \varepsilon \hat{z}) \end{pmatrix}$$

e usadas para sombreamento **Lambert + Blinn-Phong + *rim lighting***.

---

### 3. Fractal 3D Mandelbulb

O Mandelbulb generaliza o conjunto de Mandelbrot para $\mathbb{R}^3$ iterando $\vec{z}_{i+1} = \vec{z}_i^{\,n} + \vec{p}$ em coordenadas esféricas (com potência padrão $n = 8$):

$$r = \|\vec{z}\|, \qquad \theta = \arccos\!\left(\frac{z_z}{r}\right), \qquad \phi = \operatorname{atan2}(z_y, z_x)$$

$$\vec{z}' = r^n \begin{pmatrix} \sin(n\theta)\cos(n\phi) \\ \sin(n\theta)\sin(n\phi) \\ \cos(n\theta) \end{pmatrix} + \vec{p}$$

Acompanhando a derivada escalar $dr \leftarrow n\,r^{n-1}\,dr + 1$, obtemos o **Distance Estimator** compatível com o mesmo loop de *raymarching*:

$$\operatorname{DE}(\vec{p}) = \frac{1}{2} \frac{r \ln r}{dr}$$

A menor distância orbital (*orbit trap*) alimenta uma paleta de cossenos, enquanto a contagem de passos gera *ambient occlusion* aproximado nas fendas do fractal.

---

### 4. Lentes Gravitacionais de Schwarzschild & Integrador RK4

Perto de um buraco negro não rotativo (métrica de Schwarzschild, raio de evento $r_s = 1$), fótons seguem geodésicas nulas descritas em coordenadas cartesianas pela forma de Binet:

$$\vec{a}(\vec{r}) = -\frac{3}{2}\,r_s\,\frac{h^2}{\|\vec{r}\|^5}\,\vec{r}, \qquad h = \|\vec{r} \times \vec{v}\|$$

> **Verificação física:** na **esfera de fótons** ($r = 1.5\,r_s$), um raio tangencial com $\|\vec{v}\| = 1$ possui $h = r$, dando $|\vec{a}| = \frac{3 r_s}{2 r^2} = \frac{1}{r} = \frac{v^2}{r}$ — uma órbita circular exata.

A trajetória $\vec{y} = (\vec{r}, \vec{v})$ é integrada numericamente com **Runge-Kutta de 4ª ordem (RK4)**:

$$\begin{aligned}
k_1 &= F(\vec{y}_n) \\
k_2 &= F\!\left(\vec{y}_n + \tfrac{\Delta t}{2} k_1\right) \\
k_3 &= F\!\left(\vec{y}_n + \tfrac{\Delta t}{2} k_2\right) \\
k_4 &= F\!\left(\vec{y}_n + \Delta t\, k_3\right) \\
\vec{y}_{n+1} &= \vec{y}_n + \frac{\Delta t}{6}\left(k_1 + 2k_2 + 2k_3 + k_4\right)
\end{aligned}$$

- **Passo adaptativo:** $\Delta t = \operatorname{clamp}(0.065\,r,\; 0.045,\; 0.65)$ — passos curtos próximos ao horizonte de eventos e passos longos no espaço distante.
- **Disco de acreção:** interseção linear exata com o plano $y = 0$, rotação diferencial kepleriana ($\omega \propto r^{-1/2}$), emissão de corpo negro, **beaming Doppler** aproximado e *alpha blending* acumulativo (permitindo que o mesmo raio atravesse o disco, dê a volta atrás do buraco negro e forme os arcos superior e inferior).
- **Tone mapping:** Reinhard simples $c_{\text{out}} = \frac{c}{1 + c}$ seguido de correção gama ($\sqrt{c}$).

---

## Performance & Benchmarks

Os pixels são distribuídos em um **`ThreadPool` persistente** (sem overhead de criar/destruir threads a cada frame) usando agendamento dinâmico em blocos de **4 linhas** (`chunk_size = 4`). Isso evita que threads que terminam regiões fáceis de céu fiquem ociosas esperando as linhas centrais mais pesadas do buraco negro.

Resultados reais medidos em `240×140` sub-pixels (`120×36` células), `quality=1.00`, 20 frames sem trava de FPS (`--bench`):

| Cena | 1 Thread | 4 Threads | Speedup |
| --- | ---: | ---: | ---: |
| **`blackhole`** (RK4) | `288.56 ms` (`3.5 FPS`) | `88.82 ms` (`11.3 FPS`) | **3.25×** |
| **`mandelbulb`** | `322.66 ms` (`3.1 FPS`) | `61.30 ms` (`16.3 FPS`) | **5.26×** |

*(Em terminais menores ou com `--quality 0.5..0.7`, a cena atinge taxas ainda mais fluidas.)*

---

## Build & Execução

### Dependências
- Compilador **C++20** (`g++` ou `clang++`)
- **CMake 3.16+**
- Terminal com suporte a **UTF-8**, **Braille** e **TrueColor 24-bit**

No Fedora:
```bash
sudo dnf install -y gcc-c++ cmake make
```

No Ubuntu / Debian:
```bash
sudo apt install -y g++ cmake make
```

### Compilar
```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

### Rodar
```bash
./build/aphelio --scene blackhole
./build/aphelio --scene mandelbulb
./build/aphelio --scene basic
```

### Flags da CLI
| Flag | Descrição |
| --- | --- |
| `--scene <blackhole\|mandelbulb\|basic>` | Seleciona a cena (padrão: `blackhole`) |
| `--threads <N>` | Número de threads do pool (padrão: todos os núcleos) |
| `--quality <0.35..1.5>` | Multiplicador de passos/iterações (padrão: `1.0`) |
| `--cols <N> --rows <N>` | Sobrescreve o tamanho do viewport em células |
| `--frames <N>` | Encerra automaticamente após `N` frames |
| `--bench` | Remove o limite de 60 FPS e imprime métricas no `stderr` |
| `--help` | Mostra a ajuda da CLI |

### Controles interativos
| Tecla | Ação |
| --- | --- |
| `W` `A` `S` `D` ou Setas | Orbitar a câmera |
| `Q` / `E` (ou `-` / `+`) | Zoom (afastar / aproximar) |
| `Espaço` | Pausar / retomar órbita automática |
| `R` | Resetar câmera |
| `Esc` / `X` / `Ctrl+C` | Sair restaurando o terminal |

---

## Estrutura do Projeto

```text
aphelio/
├── CMakeLists.txt
├── README.md
├── assets/
│   ├── blackhole.gif
│   ├── mandelbulb.gif
│   └── basic.gif
├── include/
│   ├── core/
│   │   └── thread_pool.hpp     # Pool persistente C++20 com parallel_for dinâmico
│   ├── math/
│   │   └── vec3.hpp            # Álgebra vetorial 3D constexpr
│   ├── render/
│   │   ├── camera.hpp          # Câmera pinhole 3D
│   │   ├── framebuffer.hpp     # Double buffer RGB em memória
│   │   ├── input.hpp           # Leitura RAII não-bloqueante (termios)
│   │   └── terminal.hpp        # Conversor Braille 2x4 + ANSI TrueColor
│   └── scene/
│       ├── blackhole.hpp       # Geodésica Schwarzschild + RK4 + disco Doppler
│       ├── mandelbulb.hpp      # Distance Estimator do fractal 3D
│       └── sdf.hpp             # Primitivas SDF e cálculo de normais
└── src/
    ├── main.cpp                # Loop principal, CLI, câmera orbital e cenas
    └── render/
        ├── framebuffer.cpp
        ├── input.cpp
        └── terminal.cpp
```

## Ideias para Próximos Passos
- Troca de cena em tempo real (teclas `1` / `2` / `3`) sem reiniciar o binário
- Métrica de **Kerr** (buraco negro com rotação / arraste de referencial)
- Vetorização **SIMD** (AVX2/SSE) no loop de pixels
- Exportação de frames/GIF diretamente pela CLI

## Licença

Distribuído sob a licença **MIT**. Veja [LICENSE](LICENSE) para mais detalhes.
