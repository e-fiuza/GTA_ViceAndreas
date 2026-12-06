"""Vice Andreas - gera os extras que vem do GTA San Andreas do proprio jogador.

O mod nao distribui nenhum arquivo da Rockstar. Estes recursos sao criados no seu PC a partir
da SUA copia do San Andreas e dos carros que o SEU Vice City carrega:
  * animacoes de nadar e escalar      -> va_anims.vaifp, va_anims_root.txt
  * rodas e pecas de tuning do SA,
    pecas sob medida e vidro fume     -> pecas\\ (pecas_sa.vadff, pecas.vatxd, encaixe.dat, gerado\\)
Sem eles o mod funciona, mas sem nadar/escalar e sem pecas, rodas do SA e vidro fume.

Uso:  python gerar_extras.py ["pasta do San Andreas"]      (ou clique duas vezes em gerar_extras.bat)
Rode de novo se trocar os carros (outro mod de veiculos), para as pecas encaixarem nos novos.
"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
NEEDED_SA = [('models', 'gta3.img'), ('models', 'generic', 'vehicle.txd'), ('anim', 'anim.img'), ('anim', 'ped.ifp')]


def find_game():
    d = HERE
    for _ in range(6):
        if any(os.path.exists(os.path.join(d, exe)) for exe in ('gta-vc.exe', 'gta_vc.exe')):
            return d
        d = os.path.dirname(d)
    return None


def find_mod(game):
    parent = os.path.dirname(HERE)
    if os.path.exists(os.path.join(parent, 'ViceAndreas.asi')):     # release layout: <mod>\ferramentas
        return parent
    return os.path.join(game, 'modloader', 'ViceAndreas')


def is_sa(path):
    return bool(path) and all(os.path.exists(os.path.join(path, *p)) for p in NEEDED_SA)


def find_sa(game):
    cands = [os.environ.get('VA_SA')]
    common = os.path.dirname(game)                                   # e.g. steamapps\common
    cands += [os.path.join(common, n) for n in ('Grand Theft Auto San Andreas', 'GTA San Andreas', 'GTA SA')]
    for base in (os.environ.get('ProgramFiles(x86)'), os.environ.get('ProgramFiles')):
        if base:
            cands += [os.path.join(base, 'Rockstar Games', 'GTA San Andreas'),
                      os.path.join(base, 'Steam', 'steamapps', 'common', 'Grand Theft Auto San Andreas')]
    return next((c for c in cands if is_sa(c)), None)


def check_libs():
    missing = []
    for mod, pkg in (('numpy', 'numpy'), ('PIL', 'pillow')):
        try:
            __import__(mod)
        except ImportError:
            missing.append(pkg)
    if not missing:
        return True
    print(f"Faltam bibliotecas do Python: {', '.join(missing)}")
    ans = input("Instalar agora com o pip? (s/n) ").strip().lower()
    if ans != 's':
        print(f"Instale com:  python -m pip install {' '.join(missing)}")
        return False
    return subprocess.call([sys.executable, '-m', 'pip', 'install', *missing]) == 0


def run(script, args, env):
    print(f"\n=== {os.path.basename(script)} ===")
    return subprocess.call([sys.executable, '-B', script, *args], env=env, cwd=os.path.dirname(script)) == 0


def main():
    print(__doc__.split('\n\n')[0] + '\n')
    game = find_game()
    if not game:
        print("Nao achei o gta-vc.exe. Coloque a pasta do mod em <Vice City>\\modloader\\ViceAndreas.")
        return 1
    mod = find_mod(game)
    sa = sys.argv[1] if len(sys.argv) > 1 else find_sa(game)
    while not is_sa(sa):
        if sa:
            print(f"Essa pasta nao parece o GTA San Andreas (precisa de models\\gta3.img e anim\\anim.img): {sa}")
        sa = input("Cole aqui a pasta do seu GTA San Andreas (ou Enter para sair): ").strip().strip('"')
        if not sa:
            return 1
    print(f"Vice City:    {game}\nSan Andreas:  {sa}\nMod:          {mod}")
    if not check_libs():
        return 1
    env = dict(os.environ, VA_JOGO=game, VA_SA=sa, VA_MOD=mod)
    ok = run(os.path.join(HERE, 'anim', 'sa_to_vc.py'), [], env)
    print("\nAgora as pecas de tuning, carro por carro (leva alguns minutos)...")
    ok &= run(os.path.join(HERE, 'kit', 'kit.py'), ['--no-previews'], env)
    print("\nPronto! Abra o jogo." if ok else "\nAlgo deu errado - veja as mensagens acima.")
    return 0 if ok else 1


if __name__ == '__main__':
    code = main()
    if os.environ.get('VA_PAUSA'):
        input("\nAperte Enter para fechar.")
    sys.exit(code)
