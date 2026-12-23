# Пригоди

Інтерактивні історії для PocketBook: ви читаєте й обираєте, що робити далі. Усередині є «Перехоплення», український переклад гри [The Intercept](https://github.com/inkle/the-intercept) студії inkle.

Програму зібрано для InkPad 4 (PB743G). На самому рідері її ще не перевірено.

## Встановлення

1. Розпакуйте `dist/Prygody-PocketBook.zip`.
2. Під'єднайте рідер кабелем і скопіюйте файл `Prygody.app` у папку `applications`.
3. Безпечно від'єднайте рідер. «Prygody» з'явиться серед програм.

Місце в історії зберігається після кожного вибору, у папці `system/prygody` на рідері.

## Свої історії

Напишіть історію в безплатному редакторі [Inky](https://github.com/inkle/inky), оберіть «Export to JSON» і покладіть файл у папку `Prygody` на рідері (програма створює її під час першого запуску). Назву, автора й опис задають рядки на початку історії:

    # title: Назва
    # author: Автор
    # about: Кілька слів про історію

Не підтримуються списки (`LIST`) і зовнішні функції (`EXTERNAL`): програма скаже про це у списку історій.

## Для розробки

    npm install inkjs          # компілятор ink, поза цією папкою вкажіть NODE_PATH
    python3 tools/make_story.py story/the-intercept.ink story/the-intercept.uk.txt story/the-intercept-uk.ink
    node tools/build_story.js story/the-intercept-uk.ink story/the-intercept-uk.json
    tools/build.sh host && tests/run.sh
    PB_SDK=/шлях/до/SDK-B288 tools/build.sh arm

Переклад правте у `story/the-intercept.uk.txt`. Рушій `src/ink.c` написано для цієї програми; `tests/fuzz.js` порівнює його з inkjs.
