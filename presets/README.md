# Base de dash en ligne

KLM Studio lit ce dossier en direct sur GitHub (« Dash prédéfinis… ») :

    https://raw.githubusercontent.com/sansvirus/KLM_Dash/main/presets/index.json

Un dash ajouté ici et fusionné dans `main` apparaît dans la liste de KLM Studio à sa prochaine
ouverture, **sans recompiler ni mettre à jour KLM Studio**. Hors ligne, Studio montre la dernière
liste téléchargée, sinon celle livrée avec lui.

## Ajouter un dash

Méthode 1, sans rien compiler :

1. Construire les pages dans KLM Studio (onglet Dash), puis « Enregistrer… » → `mon_dash.klmdash`.
2. Faire une capture de l'écran du dash (ou de l'aperçu de Studio), 800 × 480 de préférence → `mon_dash.png`.
   L'aperçu est facultatif : sans lui, Studio dessine la grille de la page 1.
3. Copier les deux fichiers ici et ajouter une entrée dans `index.json` :

```json
{"id": "mon_dash", "name": "Mon dash", "file": "mon_dash.klmdash", "preview": "mon_dash.png",
 "min_settings_version": 7, "description": "Ce qu'il montre, pour qui, quel style."}
```

4. Ouvrir une PR vers `main`.

Méthode 2, générée par le code du dash (les dash officiels) : ajouter une fonction dans
`tools/presets/make_presets.c`, puis lancer `tools/presets/make_presets.sh`. Le programme place chaque
case avec les règles du dash (grille, taille minimale, pas de chevauchement), relit le fichier comme le
dash le ferait et refait les aperçus avec la vraie interface.

## Format de `index.json`

| Clé | Rôle |
|---|---|
| `format` | 1 ou 2. Studio ignore les clés qu'il ne connaît pas : on peut en ajouter sans nouveau Studio. |
| `settings_version` | Version de format la plus récente des fichiers. |
| `presets[].id` | Identifiant unique, lettres minuscules, chiffres et `_`. |
| `presets[].name`, `description` | Ce que Studio affiche. |
| `presets[].file`, `preview` | Noms de fichiers **dans ce dossier** (pas de chemin, pas d'URL). |
| `presets[].min_settings_version` | Format de réglages minimal du dash pour tout afficher (7 = option LED du compte-tours, voyant de coin). Studio prévient si le dash branché est plus ancien. |

## Format `.klmdash`

Les réglages du dash sérialisés par `components/klm_pclink` (`pcl_settings_encode`), version 6 ou 7.
La version 7 ajoute un octet d'option par case (voyant de coin d'une valeur, LED de shift du
compte-tours rond). Studio relit les deux et réécrit au format que le dash branché comprend.
