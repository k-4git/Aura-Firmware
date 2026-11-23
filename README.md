Initial Project setup for MCU





* Simple VS code setup used for the project init.

https://www.youtube.com/watch?v=W0G22cIcVK0

* In ./.vscode-> settings.json you will need to change to your default path and point to the folder /LedTest

* Flash firmware: cube programmer -c port=SWD -d .\build\debug\LedTest.elf -v -rst

