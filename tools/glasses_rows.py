"""Offline first-person visibility hints. Rebuild with tests/bake_glasses.py.

Each set identifies potentially open strips by facing, lateral block,
height (in trixels) and depth block. No face indices, materials or UVs.
"""
from base64 import b64decode
from struct import iter_unpack
from zlib import decompress


def lookup(name):
    if name not in ROWS:
        return 16, set()
    step, data = ROWS[name]
    return step, set(iter_unpack("<Bhhh", decompress(b64decode(data))))


ROWS = {
    "VILLAGEVILLE_2D": (16,
        b"eNo10d9OE0EYBfDzzZIARkIr7Y5SlGIxcsmddz6TvACPwLP4BMS9MsSQwBX+YbdbQLANGInej9+Z0179cs7MN5ndwSoOQgms"
        b"4a31gHUcWwfoioh/XItYKSLwHH+ZXuAPGeAxeLmFKmwCLzG0NTJPVvRFKSJZZnrlqSf6Yl5GsqRyyUv7lR5DFzZNH8IqOSCz"
        b"dIRnsPv0PnRgD2nfniJcpo92mTIN+WQ/UqhV1otUkUapWaTP4szGoiXnSq19JxMy9rImrVLLufFibaJ075cMV2noN3eqcENO"
        b"wjU5Jdde/iQnSrm8TXvm5TR1w4z0ySwd85Tf6Ulxl4qOP8dtKjaAYkKM9EQf7/y6zqEfzb9XXJH5miktK62QUjvJlEBlnis1"
        b"V2qu1FypuaidUTujdkbt3PR3dwbY510Gi1T59zlfyDZarm2D/yxTi1zOyBB8FefMn9HhL8/k9FWptW+p2AHf1uFrZhpS8egd"
        b"nUJyecG51zqTjMkF00injFSOVO76YTXJ1931CzbC0xsvG5HTnaf/Xug93g=="
    ),
    "VILLAGEVILLE_3D": (16,
        b"eNo11j9sU1cUx/H73huQqg4JBAohif+85zh/oCWVumMJqRmTKZ0QM0PVrSAxUImCVHUgG1OkqlKVLkjdunatREjsJLbjP7Hz"
        b"B9KgSmQiosPt+d2vLYE+Oufee8591y/2dRfdavyZc2PuXnxZrIvL7jt4HI+BTbliM1Pnrrr70XXnrhnXYNy5cdePy85dd91o"
        b"Ugyi03jauUmSk+5unBM3E1uec3e0Lue+gfeakncP4sy51L20acaixlJbPiF+iYviV/gN1uF3GEtSMZNYlcx9q5oZyzO3FhfE"
        b"JU0pubUo8HdUDJHGpt2CHmzajSRTkBOFZFLMibIlA6PqUHbTimbcbVURqRhNrN+sReNiUWOzLk8yrwWzVnMCBlERUshEWdGc"
        b"W4oKUBQrEIrNUWyOYnMUEzkoQBFSyESm5Dyl5yktUrEc5aEARQhjKyTDJm44pyO/6aLkhovq/ra9DIEJmBL9eByui3ei4XUu"
        b"gUE0ISokK8NoEnKQF4vqIMLMULpB6YY/jW2sSekmpZuUFpMwBTkoiAoLKiyoMKXClNBWhJmh7R6P2fJrUSZG7cijtu9qZts/"
        b"j6+IVdHxL91UQMs7/q2doDGSlFzU9efaUteWW7Tvl6Kr4m48IR7Ek+IHeAI/wlP4SfRY1/OZqvTp17e9jIMVO/L3NeXY6y81"
        b"egMn/nF8CS6L5/FFF536e0qe+nXxLozFG74XvfZGf8iWj19bcsPHm35TSbElQnKL5NYw6sMHJaskqySr1Kz699EmVKEmzkie"
        b"kXTxKxHBhUGU1GDbxzWq1KhSY3mNdWJDRENq4gJjn8btkExqYMW27VjbYhlW7GMODKKOj3fsLdgXhaQFB3Do410bq0MDmrAH"
        b"LeiLCsmKfYbGHRbkkzClMKQtyorqFKvbgsCoxoRtqUGyYS9YG3qiACmUYE40/Z96oqbN7IjRIV3YF2MkP4NprduzP4SGWNJj"
        b"iqZYhjU9kRG3RCjW4kBabL5l+2xAiO4QnetY28xsc3RtZrb9sQ6r7U9Ehyodunf8gv23f1+JLmNdxrr2F2Cb2KfRPkn9cVmy"
        b"R6MejXo06jGz5x/oGXr+YdwXj+ApPIPnsAovRJ+afWr22Uuf0n1KHxh1aIiuPvcDe1u74hw+wt04MJfYXg4pfUjpQ4od8jkc"
        b"kTyi3xFjR8Ox0OHIviPrEJKn9j4Z/4pj1h2z4JhTOmbmG9q+tW+NIx//Yw/dFqtGcsV+dt/5ZNxVoh1xP3rr7UdoNKmLfLIj"
        b"CjArJu3nJdC10zWypCHKQ9rQgZ6Y19iU3QRaIqwTfTgUJ1EL2uI/e1rjahx4CI/gCTyDn2EVXkDY7hRbEk1vP6SjinI8Uc6m"
        b"hKgE5SF9Macob7+NNdgWYV2e0gW7EOxCXVSIFmFJ68Q2hAXLRN/roQvuPDoQH2EkCVVGk10YRA0R+hU5uqK7ZZ+tEboX6V6k"
        b"e9HuYIHQvUj3orWtQYhWiFaI/tLnYL/7cUiu2deCsa53ouj+iMPYSBL65ZNQerCXAlGZaEakbCllSylbStlLyl5SNpHSPaWf"
        b"6Ijw0CmHnNIvpV9Kv5R+Kf0yTiKzW15ThO4Z3TPe5IxNZHTPOImMI7ALJOv0FWvkqRnaZrTNaJvxamS8+iXalmhbsn47sAt1"
        b"USH6GhYhnESJTUyzbpp106wTLeiICkl9CQRa0IYwZZHlS9Rc0qdZpqZoi3ASZbZUZnmZdWIPWiJUKdtd/0ic2pdSMsOCGcZm"
        b"2PwMU8SxT+btylgFG9M98hVswBaEsYhkRDIi+clgTMtvOl0kDP32G2d2HQmE6FzR527TLgSGbh6B1+KDxr5wunIkt5gitoSu"
        b"KsYJvCc5mHkGYfmC0w0pEKKw6wXbZxUs+pLnE1UIycHYBUv+D2bxBDI="
    ),
    "BIG_TOWER": (16,
        b"eNolzDsOgCAQhOFhlwsQlURir9eygnhssfBR2dmtLFRf/kwy6DGzByYEcjCnLNwpkcdGUJLW1eqV1TpQls88Ukh8Cx1lq2yF"
        b"8mBpFx4QOStJ8bV+7fIpeA=="
    ),
    "MEMORY_CORE": (16,
        b"eNpjEGHoYJJiYHr9v4/pyX+m9/87QNQHCO/D/79Mj/8zizOAJACZIhW0"
    ),
    "NATURE_HUB": (16,
        b"eNo10k1OwlAQB/D/tAkqCLSg0YUXISq9AmyMiUuvwAFcusQb1JUumhB3JF6AtUeQGDR8FFASWZjxP52Q9OWXmfc1fe+hhI40"
        b"gBK6cuycAAe4kppxY5RxjjpQwVBi4BA9iYzMqCJB00iZKagabzahilgY1XDHxkRBhD4bvwcn3REbj0bsnGLAesgLQuAMCwjk"
        b"QyMhn9qVfchUb0FmeslaScI9Za5g1UScruxBFtqTspE5Q6kYIyPXFosnbVsl91VyHVlyqdfcKBhrjj8NJjrArwZLfcbUsD2D"
        b"NacXXCA32h4lO5j89uiHRRRkzit3CTbet9GOfGmwJTNnrmHAn37XsIQMY2OAiYZ2rGsNa7jH0kixMJYerYy6J+s8SBLx/lZG"
        b"grXRZ0lh5EMiPBkx+zZG6lFqQ2KfbhTRUDikwXvnKk20bM2mz2vy2Ww1POJbKrDoH+XexJ0="
    ),
    "PIVOT_WATERTOWER": (16,
        b"eNpj/Phfh5mfgfHL/zOMvAxMb//bML7/D6R4mD79BwCnhw0E"
    ),
    "WALL_VILLAGE": (16,
        b"eNpFlbtS21AURe+1CxtjsGeQFRm/DbgCQmZSpEiRMkUKPo2Cgk9ImTJfwasDgy35AUjyDGBe6W7OvQsP1Zqz9zkLkACrnKrr"
        b"plI5daBbSuVVUTcs3LTEtMRUYCowLYPiAofWUlRHdlohXAUl4Ku8XlPqk1gEgSpnPFABvlJVVqp0Vboq3bpgDXigAqSrEdYI"
        b"a4R1wjphnbCBpUHXoGvQNQmbhE3CFmGLsEXYJmwTtgk7qDt0HboOXZewS9gl3CDcINxk2mTaYtr6mOSgpwL7eHp0Pboe3bYq"
        b"6aLFvl5RagfsCiT8zLTHtMf0xUGHpqhLFgc6B/KgAJaB2zyUc8GRXlI6krucRQm4zYjNkclbS2zKmQBUwTqogTpogCZogTbo"
        b"gC7YUDrBmeBMcCY4E5wJzgRngjPBmeBMcKbmRFcsnDPFmeJMcaY4U5wpzhRnijPFmeKcYZlhmWGZsTljc8bmXJ7SnsW+3gY7"
        b"YFfpJ3ms2ypzLJgbQWBxIgcOyxan8gIEZ+AcXMjLiS1+gz/gLyhn3pGYzKXIYosicN3logvs1Gelz0qflT4rfVauWLkyq6Cc"
        b"eYesXHN3TThgc0A4WIRuc0g4JBwShhyEdCFdSBfRRXQRXUQ3ohvRjehGdGO6Md2Ybkw3oZvI03Vw3YRuSjflbmp+aBe6lSkr"
        b"N/KOYgsX3hDemp/awYW3hHec39HdmV8WMWFMGBMm5qt1JuYb+A7cu72XX43QZB7kWxI8yjfo4KY5eCJ8YnoGL4QvTK9Mr/JD"
        b"C96Y3uj+yVeITLYo/1jOwLlFWx9b7FusfOAEnJrsmvxDugR9cAWuwRCEQL6CJ58IFxbuzuPO487jzuPO485b3JXlxTqMwcRk"
        b"K/IRcmHhZBVkFWQVZBYDMAQhiMAIjMEE3Jisj9PH6eP0cfo4fZw+Th+nj9PH6asAS2A35aNH/tgFgb432aY8CYcD/QjmJtsS"
        b"PIBH8B4+WxwyHQn+A4+ShE0="
    ),
    "INDUSTRIAL_CITY": (16,
        b"eNo10jFOQkEQxvHZt0LsFLD0BHgBay+AJ7Cm4QJUFBYkxoYLUNKbV1lZmGhBZUfjBWQfkYARSBzft/9Q/TLvmzfZnayZXUV3"
        b"M7uGW+jDCB5FoDPQEsgCWdM+i4ZlmmZndhmDWctmsSVK0aZq5yosPRVt0YuZaexYSK6WmhLmsBAVWUVWkVVka38tgriLDWha"
        b"2Ph9PBFjsaXaHqsH8eOL4lR8ip3r8OHPdc2aa+jDCHTb4LQ4LU6L0+K5pfjyQfwSQ5jAVOjumT20+dg9ksQNVQ8GMIQJ5GGJ"
        b"YYlhiWGJYYkpiSna7lKUMIeFqMgqsoqsIlv5U1yJZ3iDD7Hxl2Lrxa5e+TesvdjXu96IsThQHXIV9Zb+PAbQe/n1eG4aXfMO"
        b"Gh31epaihDnoSPWT6cIMSphDbumY9lKzB+2lpgs30DuSfxhSTUDbjRc2gCFMQNk/tGuACA=="
    ),
    "ZU_CITY": (16,
        b"eNpF08lOk1EYBuDT7xDjEuMYwtDSmQ60tYlrN4Rb0avAxJAy1A2KZdldL4ELMBFlktJWRgXjQq7i+L7ntXH15JvO+f7+f920"
        b"m7S0czNjHooVyzs3q+SskklFJCNyzqWUTKllXtH8OGpZkbStIBClkVwQJVEm62xJuw21xM4MagWxIEqiTNYVxYGsWrJqyaol"
        b"qxYSo7gEQZTT0TmN57VnHlFBxGjJJ0VKzJNlP+dcQY9ZBKiVAWoVUf1PmpzbtCiRJY+jF0UNv9IM6XD5mpJ1RKABsMtznDIn"
        b"kqRgU841lWwq2dQSTQ28iCT64Z1lyY4tusRpWMMbAz1slhggSosMabNzoM5hSNpj8YykxLbVyY7VSI/jJCMwPgotLAHWeMNI"
        b"N4x0A4ktbdXaqu3wTNIgPSV7GohnnoVJe0oeiD18kYmLcJ9cjoktV4pusDWWuAUYv8PRFVF1dhQ6Ngh2HLbsjmxbn3QYfUP0"
        b"h3xkdBLOWRuE13YYbBRekbPwFgWwOqYvTkkLs2BTtU3Vlv0w2EXYxUsALYtscOAi3PPY5QrXYuBa0Q9sfUJWMGs/xQ1u/05i"
        b"dItTRsE/ce9xH+jgqfyU69kweP6Lj4Pnv/hIIJrDB7YfPP+p/zgQh8GnFKXcS38W8GlH0iIjcu4+T8m5RxwnB2TFfonfwefV"
        b"kkfts9gTX8RXsS8wXtBA0W2xs+g+sLOIR/lEuoq6nCP7AnMLaDkkE/4y+JLbxQcBWnZONixG3TEx6f118GW1lNVSVktZLRXV"
        b"KqpV3Kbojom1CZ5SdatMVtVZVUsNT9QXp+QNvpnIUOBV1VE7IbFWV62uWkPJRkz+Bb6TonA="
    ),
    "ARCH": (16,
        b"eNpF1bFSE1EUBuBz75LdQIImIUClhT2MeYNQWYpvgG/gzljQma3WUZ+EypJSO0p5ADChcUgggQRJIMD1/OfPjgXzzX/uuXdP"
        b"dpNFRDL3XAQ0RZx8cA2QuQrI3YqI16KmSN4SS0tSA6WCOoiZ4iJ1sD3Ww5SEawnXEmkXVEGHLdZZZktZdkmHxQ46y0VLXlAh"
        b"urbMTlAhi+IqeQYytmRsydiSs5izaIetSqZ/UtNP60HqSqDjhEQgA3Wd04N3xFrqcuCr4NCvgiPQkG20NLihwQ1r3LAmbWxY"
        b"k12vQzTZ2ZQ9Yi3rTOs6S0wSkQ0d0BFPlkDKYsriotOm3rCp3Un4pUvKMTgNP70DXaYe6LKlV9D1JXFnTP2Q6oUUTOYGAZdV"
        b"cD0jAou1TGdRcqSLgHEVS5dMw9DVb5AbFVzpt0vJ3bK4K6YrTWVixa/kG7jWCxkZsc5xEIw05tqYa+Ni7dDXwRGYhBo6QUwS"
        b"UgZ1fe5GTKz4Gp8PlIittXhKi8UWi/b5JiEldkMmHGnCkSYcaRIOfE3cDWcBJZKQMqizaLOAhNjaJtc2udbGgDdhh7zBU7nh"
        b"ZW/0skIcKRNby7lmI/3luCAmCVmsLYOMLRmmBjFJSJlYZ85OO3qm2xvi7sO20wfwQB7DruLP9Z7NgjEHKVPq7oLvhz3yHgx0"
        b"n2EbBuwcMg31fk7AoR+DIzDi2kjXroO/1SFGZJHGIGPKmHK25CzmKE71lD5IiW2fcvuUnVN2ztg5YycYgI9MeYEVPyPd6ZO+"
        b"AFvYfq+/hyEZgUXxCzrv9Wd4QrrW4nvkDPSYekx/kOacZc5Z5pxlzlmApX2mnMmuAE6BnfLAUx54yiMTGIBFMWX67n8H/6T3"
        b"pU8GIGPKmH7g6Cd99yiBnYGdgbc18LYG7gvcBy7JENicgXcC9MAxi8dMPb1ChH9u52QUIq9v0z5YpH2sRfre7YMOU1agLUvc"
        b"XvpPH6RIMQ+LuRazmDAl7EwEtyda0aPvQlTRf3yzEFVlC6kqLdJ2U7ADVpmeySe5ClFT8PWO1gU/iwgv/9sQvZCuPl9jDnpM"
        b"ff0GRS+ZXslxwTz8Axdl4uA="
    ),
    "WATERFALL": (16,
        b"eNo1081u2kAUBeA7Y0IWad2/kErtovAGeMUrdlGJ1+gblF1jqQtL2cTqgq5SXGL8R0kaWAApvb3Hh7D5dO4cRtZ4LF5uxH6B"
        b"DJ1xImPpiHSlj9SVATi15MAxDV0HROC5TOQNOSc98JUkHCZIIZshmyGboWRMc5KTkjRkSVbkznAz9a4nrtSJbW/EJCGF1YwS"
        b"VKxUXKv1C4nJcXgFGq41XGv0G0nIsdLuudOB8+L2ei3Go0buVNxBx3Z8Rh/pn96IAzi6lnY4sjNzyiHwYMA0YBq6gHTICYg4"
        b"jDiMOMRm/rs9xEb9VF+4qfo50y3Jn0jBgmnBVDCVT7TDmqm2tAbe/VR/r6W7V//HDrIkFciY5iQnBSlJQ5ZkRe7Ag511BSZM"
        b"l5KT32QFYqZEClKSiizBNdLauCU5KclxrSYNSNlM2UxZSVlJWZky/UBzw+HGhlMwkwVZggxpq6/sQvidPfWe/AUxU0L69ro8"
        b"rk3LyG6C3+snOYAxaf++txeuICJt89GGRxREpF07cGtcsJ0GYl/qFgztchoRcPaFb0G75mxtB0bAy0cxuvISa2eCg2zJyYIU"
        b"pCQ1SFlJWUlZSVmZSQYy8EwuUQEViEEon+WXBq8tPWhwbnuuAW5d0GPqMV0wXTC9ZXpH3pMP4u3z/g+vriWC"
    ),
    "BELL_TOWER": (16,
        b"eNo11k1rXFUYB/DnzFkUkszMfZ0kt3GaSiFpsZBKMKlC2qKQqdY0cWNU6mdoii5EhAp+EP0Cbs1C3fpWioI7Ny2Nppk7d2bu"
        b"tEp3x+f//DPQ8uOc87ycc98mMiv3G5HInIxlBmy6tkiTo6bU5IJrgldcRnKw7xLwNUerviPSkmPJwVAyYFVarNKSVdcC6yjW"
        b"miZs+xj0fEQSsMfJ93wq0pbv9L/+O9QZZclFwNLbsu+1USQ/oW0kj/QAymOy5DJia8toG0kP6ZH8jmNG8gf5k/xFnhDrEMu3"
        b"aBvLz+gQswNoAjtfLM85+ZyRZ9wMsZDCpWAJFwucjjJwxVnCVw2NTNgokQfSAVYazBELqTmqOXpBxM0SS3fOJm0TCTeRyDz6"
        b"Jeye6A23STtfopdc11INSYHtM5U1FEu5wVTvmGEJ6TRhx1vCLm5cqndMyXiGTIudEpMELJHLXHuNLKNmJhe8XvJc2pjMJUVe"
        b"Ljnp4P7lsoAzLMolV5CzIoU8FGNMarLBtS1yg2yTHnmH3CLvkh1yW3FPwkPtolxyytGUDe2uvEG2yDVynbxJtkmP7JDb4Gm4"
        b"os+gkYJX9XFTlv2cuJNwIsaCO6VJWqRNUtBlyOqUFrGQb5DXD7/pG6IcoWafNfus2WfNPtP7YVPfOGVPb6orGVkysmRkye4l"
        b"E8qwTvb1hXUDRg7CIiYHejDjDictpOJ2q7CPySp8QD4id4hFDjk5DPcbswCfBDcKhzgKsNEaio24iREjR+F13wLbTNjFaBzw"
        b"8VAOyffELhaISQps13UQfUyVLkfnfZNo5CQ80s+CckRq7GUSzjhb+1I/o+6ZhsTgMRo9C8eI/DfgvW2UYV7vjDEgQzICC/oI"
        b"GCdkSGytICt6vQ0brXK0itGApUGflGRALMQ64B4Zd5lwj3xKet7y3vYV2POaXrF0xWIVq1ThHEeH2CdunDJk5JCRQzYacm0U"
        b"fhTDQsAYWIjeMWdrFjlmyJhHwc15Cm7iROPwBdd6iKxDG2t1SIjl1cyrdZ8lqUDBkHPkMukx8n1nxfbJh+Rj5t1jzU/IZ+Rz"
        b"8rIfA7tYtV4szZtwSxNuaRJSYlua6F5OGYCCay+RFdQEfVKSEThoHAc/o5/7Knj8Tiv4ZTbuNk7AQaMf9Hn/TwbgBcm0irKo"
        b"R1G6+owqm5xc9prQ1u+1kemWFGxQ6XLURR4YkhGpwYq3yYuoEknsDOsXsVikxSZgkWsF1wqudadUZEhGYI0JPzDkqjd63tZ2"
        b"vCXscoRLru9lhISYmwAlyDjKpqMBqcAi1wquFVwrnBVb4lqXk7alWP/IGAf9qFiVhFcpYXrC9IQJCSNTRqaMTDWkAl1OvqXv"
        b"mGKRGSczNsr0L6Q+WCPn/QRYZC6/6gvkc9bM2T1nes70XC5ybZ3scu2AbHkLse4d/WumAr+QB8RKd9i9I139Avh53YSOzurv"
        b"7T9gw/0NrpJr5Dq5QbZJj9wkt8iO8j/PxDTO"
    ),
    "TREE_ROOTS": (16,
        b"eNpj5mPQYHr3HwAD8QIp"
    ),
    "TWO_WALLS": (16,
        b"eNo10rtOAkEUBuAzsyaCl4KEiyYYI1FjaekDmGhhwaPBG+Ab7NhgY2yM2FhYGS+gXIKAQEw0anc8//5r9eU/58zuzOxKUWKX"
        b"E9mUD7AlDR+RBXCBVJEaUoW9isQ+K7LNtC2n6O1YMQIB7JI9IyPuRet+Tdyrxn5dXJf0SF8brgCSNGCa6I3Li3vXFpjpsdsA"
        b"sSuBc1dM8MZcD10ZHJMTErsiKYEzpnM8eq6XabLl/kH3/acmfKlv2ya+QSDNf37Ud9gDafoFgcXAYmCxyWKy7lU/3FR9V6v2"
        b"Tt+zfc7ACehbz0aGemrTRmzTCV3SI30QmALSm9awYGTnm4E01dOinxLrjW1kDlpuTCbgFkzsrgegZRftceVjYmmmDTt4FNm3"
        b"vQexXVHCIwhMAWmBI4vW64BAmlieYTHDYobFrOxjedZ6bdIBgSkwJZNLnFz+58A/abTCBNL0rNGq3NnfZSTFnBwh5aRq/1qU"
        b"lys3Atd2PgPHjApMBUsjYqnIVLYtDfUP/btXGw=="
    ),
    "INDUSTRIAL_HUB": (16,
        b"eNpF089rE1EQB/DZ9xYU0pofxRYxWbUboYdAj+YoVKh4SQ499NCDR6/FwooQ6LFK8ocEAumxgpD/o6ltkwoa22xD26Mwzne/"
        b"KZ4+zMybnX3v8SQnNZ8Tycm6XyCLpCSyIG3/UKQgA1cA5fARiEDRkssiJbaX5AtYlkOXBwO3IrJCKtILI5FnkpAumSf7YFUO"
        b"fBW0yV//FKgvkwr4GMYisXzCkpgNsXT8S5GqtIzgWFuWDIZas3bjvY/BB5KQz2SfHJAO+k4Ug4JT7YXGOb9yrs2wBHaZTEiX"
        b"zFf2wYgNI9ZGrI1YG+s3XwDqVyW4IL/1ux1WMLkHhxVc2VfyAPeQYdGUS6a6hijVQ/dYgmvFBQQzLYd5EIEbbfsHEtxaX07c"
        b"0A7kWI2vfgg64IdNH6vDjk5BQrqkR/pgrHskS17YHkbqflr7iTr8/C8wcBPyh1yqm7A2YZTqEeal2givQZNsA+whJVlU85fg"
        b"FWtvyCZpkC0yb98BM62T12SDvCXvSIM0SdaOU7pSd/efG3Kr9hZqljTW/ZTcqd1IVltklJcnYQrKJAIFWQtnoE42yTbZAUUu"
        b"KUqN1MkWyVaWOGGJ85YYVeTI24RI9sIz0APPZZckJEu+uKcPqrJvN2YPpGXXb3Qs+geq24TI"
    ),
    "WATER_TOWER": (16,
        b"eNpF0T9SwkAUBvC3myoGkt0kyKApKHIQz8MJUmpljgE3gMrD2AozQsYgSr3u9z4dq9987092k0gqDzYTSaVNapEbaZIcaMqY"
        b"MlmCCdOEaco0ZcplbTzQYiGP5pcCaK+QDXkxDrSc1IOcPGPSyRY94MGO6ILniOeI54jniOdIyfNKeUKqZGUXIjWZ8RIzXuI2"
        b"Jkc0aXHONNdk9mFlK9DZGvTgwOIxvFon5hTaJBUzBLy0+Qhro+CCige7eCXFES022Bu5MHJh5MLI3vmfXOwpHvsWlAPo7B70"
        b"YGAPxPQZF05gCS5MF6Yvpu8/tHhlumpKXPwE76BJziHxTOAINkR7Jani/4vUZBG/dXzKXWQAHVMP7rX4A6gFp9w="
    ),
    "ANCIENT_WALLS": (16,
        b"eNo10j1PwlAUxvFzbyEaY/ElUdAo4Au68rGYBLcOGFcGP4CDg06iE5MS4+DgZtxFAxSUF10UjAtgjuf0sdOv/3N726YtLVOe"
        b"4kRKguQopxXHcBWsy3BJ8bSSIfc6TNKDksIwRWUljUqjNmgPeCAYbtKp3FMoWAfMEm0RaWWkFpWyjSgVHe7QkXGVYG2XCiYC"
        b"osAFMTAH5gNkg+mxJ88akCLT55zcXcgr78IamS8umYxSVQaoIfjmotlSghrxid1WqsqYf3RtzMdW1iY4c8JnVvhlz+yQrfGh"
        b"+WShJJe3L1yxI7Z1LtgBGLJtyJP12TZDzqmrXIBLkDWCj1N8VAvVQrVRbb6ioK5BFdyAWxBseOU7rTd+VDrsK13QA/0Ax5Hv"
        b"UGMnIq/1iZ0omArxlGk6UGboQ3Gx5lLJPLMTQ82B+ZCiskD7eulF+VT/yAb9IxuKR012EqhEWGWqAxmukE8d0FWypgGawAct"
        b"0OY/fQQGkw=="
    ),
    "CLOCK": (16,
        b"eNpFlEly6kAQBRvMLb4xg2YxWAsviPAFuL2ZJLVGDH0J7/S7Oq3wKiPfKw1UA2qtPmb/lBK8gjl4AwuwBCuwBh7wQSD4lJt5"
        b"6jBLlPIt5sBagAVYqLRaCFwYEkbqZxIIXBgRxoQxYayO8hIJYUKYEKaEqX2XVOC6lG5DuCHcYltsh+1Gc4/dY3vsHWRsKWNL"
        b"GVvK2FLGljK2lLGljC1lbCljS4IQRCAGiZrkg1zn4AEfBCAEEYjB73Up2IAt2IE9eFeTgicIMsFBwpKwJCxt6AHbaTpNp+k0"
        b"XUVX0VV0FV1NV9PVdDVdM/xMNgI30tA1Y3eUz9cy0jLSMtIy0jLSMdIx0jHSMdIx0tP1dD3dfdD2e2hR22+ehRu5M/KNfY/m"
        b"LngQPggfhE/CJ2Yww8EZDs5wcIaDMxyc4eAMB2c4OMPBGXdi0y+LfHAoQAk0qEANGtCCDvTD9MRdziMOcrMLdsGumMAIfsPD"
        b"7DlMb3a7vcCN3OhyLMcKRgrCgrAkLAnLMTzK62o6TafpKnsOd4ELK8Iaq7EGa7AW6/5QgBJoUIEaNKAFHejBHTyGl1f7M/wC"
        b"J3AGF3AFN5CDApRAgwrUw8uce76NOMitF9gCW2JLbIWtsDW2Hu0oT/fsf50WuM6j8+h8Op/Op/NtZ98zoAvoAroQC7EIi7AY"
        b"i7EES/9wAmdwAVdwAzkoQAk0qIb/w/MX9Q=="
    ),
    "CMY": (16,
        b"eNpj4Gd4wcTNwMwDpN7/BwASIAPs"
    ),
    "CODE_MACHINE": (16,
        b"eNolzkELgmAMxvFn85IHLSFJCDrUF6qv0UmNQOir1sFDaUmlUee1udOP/8ZeXqR4UQwskHMErJBwCGyQOpmzVKiXjuagQXac"
        b"GHtOQR/ZWv0k4zX4LCF/hS8yMa6S81O40bveyHkwKqPVehuFV+lVeh2Mu+50+BjvglB/VksQodAnRlrj6FU5JyP23RQtNUZH"
        b"NwlmKHX4Bw7wXx0="
    ),
    "CRYPT": (4,
        b"eNpF2t1PnGd6x/HBPsk/0Cpq1cbd3azjl4BtMOCAwQYM9hAPBDs2SlytpaDKqqIe78Ge9CyHOURqq0wVtiEL8QuDZzBgwAwG"
        b"PNiAgcAYe8Psiq5QxR+wBytNn/v5GO3RV8/9cl2/63e/zPMgEn+buJ34eSIRUA2tcC0grS+tL60vra+kr6SvpK+k70jFz6Ea"
        b"WiHqezcK/X5AGkpwpOItzsIl+DSR+LtowlGog5sBaY1pjelEB8R9JX0ljUcq6uDtUzTkH6Mo7wX0J6oC0p5KcKTiLb5IJI5E"
        b"OAYn4EOogmo4B+fhClxNJH6W6A1afpb4KvF5QL+nIhyp6EpEJqYTxwLi6b+IlB0L2E+cCIjT/kK+gE8g8uX9aOSJgDuQhkHY"
        b"C/il7L808peJPvgSvtLXDwMah2FRYxHeqYjxLsR+BjRAM3TBTYisOyrtUQKPEniUwKOJXYh1fhBNOArH4G3jaaiDBuiATuiC"
        b"TyDy5Zi0x6Q9Jt8xiY4nGsOmPc6X40Ye58txE46z53jiN0b2GzmocRgm9RX1vQ29D3/RF5t13A45robjajjOs+PEH+fZCVpO"
        b"EHHCcpyQ9gSzTkh0wkY5YfpJpZyk8yQHT9ovJzl4koiTBxNisz6U70P5PpTow+gExIgTVSYuh5iVzkqlCZXMqjSvklmV9lIl"
        b"EZWOU6UFr1RKpQyVHKy0wSo5WOngVcpeqdrKAxH7EPtZ6WxW2iGVbK10v1Sqr9LmqyK3SvYq2atYV2XkKRfLKRWdcmuckv0U"
        b"I08576ckOmX9Tpl+mgWnlXlahtNUn0l0h2BnLM4ZGc5EWyp+GvA0DEWNu57eq4if4vU7o7Az8lWLUi1ttVujWvZq2atFqSai"
        b"WrU1bpQa82rMqzGhJio6ftr1tAf7EFtQo/YatdfQUmMTnWXyWaHP0nJWlFq11xpSS3yt/VJro9RyopYTtZyolb3WpVNr3WsZ"
        b"UktLLV9qaal1gGqte518dSTVkVSn2jpl1hFYT1K9kfWG1BtSfzAktqDeLqh3nOqJqJe9nhP17p5zgp0T7JwoH3Hio8Sv4LbG"
        b"PrgDv456I/QbMqBxEMb0FfXtanwb+s/6Ypc+ouwjyj7iS4NEDRI1WIAGGRpkaLAADUI3CN1gHRpsogYxG5XSKGYjexrZ08ie"
        b"xoORsS+NfDkv+3n5zjvo5yVqErPJNdPEniYZmsxr4kuTi6WJ+CbBmohvYk+Tq6RJKU0HGfYhdqnJHdJEZ5Nt0yxfs3zNXLrg"
        b"grjgAF3Qd0HaC66LCzJcEOwi8ReNvGjkRdVeNLJFtS3ytRjZIl9L4mt9/TAJu/r2IT4ILX7/WqRtlbZVsFb2tMreKm2rI9Nq"
        b"XpuK2kxoM7KNkW0mtMnXJsMlGS6ZcMmES0a2+5loV1i7ke3qa1dYu9+HdoW1q6jdCW+3Ku0KayewXdp2r4ztdnK7peqQoYOW"
        b"DtV2kNQhdAdll4m4bORlQy4f9MW79bJEVwy54rq4YuQVC3fFhIBoZNIbRFK1SWc6SVJSvqRgSbUnvUgk1Z5MfAMD+gZhGCaN"
        b"LBqyA7v69mAf4mOfZF3Sj0bSj2KSg0mFJTmY5GAngZ0EdsreKXSn+j5W2MdGfizKVROusueqeVfZc9X0q6anTE85zCm+pARL"
        b"iZLiRMphTnEiJWZK7SmnOKX2lAwp1aYc35RqU94HU3Sm7JAu+brk67IOXTJ0CdbtaHc7CN1GdhvS7Wh3H4zci37VI8T3YDd3"
        b"u+X7JOqLnnqiPXE04Hb4mujxJRXQDK0B/YakDSl6KnnaFWUf4oPQo7BrMgREy3hDfZ/p+8yi3ooy/FNAGkpwpOIt3ocP4Syc"
        b"h4twCa7CJ/Ap/HOi4j/LtxP/EJCGEhypeIv34UM4D5cSFd+W7yT+JmAQwkdhhA8qoqeBclAdIQ0lCKpj/ByOwmmohjq4mKj4"
        b"n3JvtFEi9MNi5FKEHU/hAzVCHOy7cljwGCcC7kSrEiHswQhx9u8ORsYVfSfRYPmDIH6Q3EEVDaposLwH8bxBcgNOQBVUQx2c"
        b"h4twKc4QDPm+HL7DI9yBQdgL+F35ctD5O9X+rtyn8Uv4SmM/DGgchqLGXU/78E5F3PguxOKHZB+SfYgvQ0QMETHElyGFDSls"
        b"2IoNizLMgmEWDNsTwyYMW8bhv847C3VwDs7DRYjs+YGyHyj7gaQfSLpbbkz8fUDsy12+3OXLXYbcLU8aUvS0A7uG7MNfDIkN"
        b"uauUu0q5q5S7arhL/F2qAxqgGaItdY/ce+TeY+Q9qu9ZlXsy3OPnfTvrvnn3reb9ctrToqeSpz2I1+8+ufcFu0/ufXLvk3uf"
        b"3Pvk3mfyfSbfZ/IDaR+Q+4DOBxKN2HUj3B3h7gh3R+yzERWNcHeErSNsHSFwhMARAkcIHCFwhMARAkf4OcLPEX5mCMwQmOFL"
        b"xvnLkJthT8ZpzBCfkTYjdMYZG+X1qJijYo5SPUr1qHmj5I6SO0ruKLmj9u6o0KNsHbVbHwr9UOiH5D6k8yFlWX5m+Zk1MsvW"
        b"rE2b5W6Wu1nuZpWZJTd7ECyWmyU3S26W3Cy5WTqz3M1yN8vdHC05qnO05GzaHPE5l2NO2py0OWlztnBOhjFX5Vg5/PbH+KeA"
        b"uMwxF+eYMsfc+mPKHLOaY6ods4xjlmNMojH1jalvTH1j6hs7yB7XN2Z7j9neY1ZlzPI/Ut8jy/FIKeMsGKdz3AKMUzbO+XE7"
        b"eZyWcVrGaRmnZZyWcVrGaRnn9TivJ5g8IdEELRO8niBpolzytOcpvOnEeB+i0JOiTNIyScskLZO0TNIyeTAh3p+TfJlkyGNR"
        b"HhPxWPbH0k4xZIrOKSs2Vf514mbAV/r6YUDfMCxqLMKuxrcx9yE2cor4KeKniJ8ifor4KeKnGDnFyClGThM4rYZpGaa5NOPO"
        b"mrH5ZgyZUcqMUmbUMEPuDGUzLtUZymYOgoXv2xgfQhVUw1k4B+chcvcJW5+w9QmBs+X6kG+W+FmSZo2cZeQsI2c5OMusWZJm"
        b"mTXLrFlaZmmZZdYss/KKzsuQd/DyEuUdtTxlecryfsPzouSdlblydxAxR+4cP+eEnhNsjrI5FszJPseJp0Y+NfKpfE/lmxdz"
        b"nsB5Q+Ytznz5a339MKBxEIahqG8HShp34W2GfYgdnKdznoPzHJzn4DwH59U+r4YFAhfUsEDggutwgZYFaRfkWzB90QW46AJc"
        b"5NmiMhetw6IyF63Dort10ZW3aB0Wbb5Fche9Ni3abosELlqjZ5Q9I+kZLQXiC9IWDCnY8wW2FthaMK/A1gJbC4wsHATbh9jI"
        b"AiMLlBUYWWBkgZEFThToXOLgEi1LtCwpc0mZSw7XkjKXlLkkynPTn5P7nLLnsj+X4bnt9sLIFzK8UNgLNSwzZJmIZQuw7D5b"
        b"Lv8mvPot82W5/A2M6St62oH4gljmxHL5PYgNWSZpmSHLDFlmyLJSlsldoXOFzhVbaoXcFVtqheoVoVdEWXHGVm2pVVFWLeqq"
        b"KKvus1U6V5m8Stkqk1eZvMqzl6K8pOWltGvuzzWerfFszZA11q1ZjjXbZo1La3xZo3pN2jWGrDFkTSlrDFljyDoR607HukTr"
        b"Klp3SNbZs+6QrNO5zpANt9QGXwLeh9MBcbANN8qGV46A9+E0nA0o6Ys92+DSBoEbzNrwPrHJl037ZVPtW2IGHIMoZtFdUHQX"
        b"BFQF3NEYaymaV6SleDAvnbgYMGhkydOep1hSkZaiS+C1tX3N5Dee3nj6yQL89Nenaoii7Dh/O5Zqx0/djgk7ouw4jTtWbIfl"
        b"O3+dHvlS8qeBkj8NlPxpoORPAyUZSjKUZCjJUJKhJENJhpIMJRlKBxni39SAq4mKPxr5x3jIoW+j7P9VjpCGEhypeIv/hu/h"
        b"B3gAj+EJPIMX8LJ8KPyB4R5MwHT5UPhY3ikfCt++vy8fGo7y/UfAkYrfwneQgwl4Wj4UPlejvvCd+m1AP6Q1phNDkIMJWAgo"
        b"GlnytGvC22D78G5FPORI9Ct0KHx9fg8P4CE8Cvg6BAufpDFiQ+4xJOAh5OARRC6FL9PfBvSFfPejSyBGWmMJYgsChuARRLWH"
        b"T8vvAtIwCHuJTPlQ+ML8NqAX4gwjJoxINMKs8L0ZPw1DUeNusC58b75FHDM2JCNYRrCMYBkiMrJnTMgQn7FRMnzJ8CXDlwxf"
        b"MgrL2DYBfygfGmVPwHcBscmj7Bmlc5RLoxKNcmlUsFEbZZRZo2I+FOwh8Q959jCKMhQQi8+yLsu6rAlZRWdVm2VdlnVZ1mVJ"
        b"yrIuy7osJ7KsyxKYdQICMjAB0UHIyZcjMMfWHJ05+zNgCDIB+xBbkON1jtc5Xud4neN1jj05aXMsz7FnTPYx1Y4ZMqbvEUnj"
        b"7Blnz7gJ4yaMHwz5Sl8/DGgchGFY1FeEXY378E5F3PguxGaNM2tcDePMCsiXD03QMmG/TNAyQcuEFZugZYKfE7SEj8IYexBb"
        b"N8G6CdZNsG6CZxPO7QTPJlk+qW+SWZO222O+PCbisURT0W/qtwG9cPsAcV8f3IEv4WtD+mFA4zAUNe562ofYsyk35pTtNsXB"
        b"KQKnWDfFummSpomYln1a2mn32TTPpnk2HZXyLfw2YE9j7MQ0B6c5OM3BaQ5OW7hpZk0zcsaKzcg+I/uMEz4j34xEM8qckW9G"
        b"vhnBZlj+RJQnojyh+okoT8ybtXdnLcCsBZjl/Kx5s5yfZfksy2dZPsvyWVpmeT3L61l+BixB9HOWJykvdJ6kPEl5kvIWLq+i"
        b"PAfzFi7PyLz1y/Mz7yDk2Zpna54TeUuct8R52zRPWd5vcd4vbP5AYHy056zDHLlzln/OOsyxYM46zKl9jtw5aeeknbMOczLM"
        b"yTAnw1MWPFX7U7XPW4f58q/g9gHivj64A1/CV4b0w4DGQRiGor5dT28T7UO8YvMMmSdwQb4F1S6IuSDmgqIXBFsQbEHtCxZn"
        b"wQIs8HqBBQveGRZYvuD1Z4ETi/ItWulFi7poNRf5ucjPRTEXxVwULGAF1mEHotDPhH7Gs2dqeEZ1gdcFJhe4WzCywN0CWwss"
        b"KJheYGuBrQVOFA5i7kNsa4GtBZKWaFmSYYm7S0IvCb0k9BKTl8Rc4u6S2pfUvsTPJRYs8XPJPnuulOese8665+Y9N/IFES+k"
        b"fSHRMkOWGbIsynK0wbYC+jUOaNyFfYjLXHbQV4Re4eCKG3NFohVX5Yr6VqRdse4rds+K5V+xiVbUsKKGFXfkilJWlLLqpK5y"
        b"d1X2VflWJVold1W+VTFXRVk9iBJvooDXEBn5UsyXYr4U86Uoa8xaY9Yas9YUvcasNWatWdQ1+2XN1ljj2RrP1uyQdfnWZVi3"
        b"7ut8WefLOl/WGbKuhnW7YF2UDYZsCLbh6tqQfUPtG6ZvmL6h9g0HaEOUHxX9o6J/JGnTr8Wm2jfdUpss2JRvkxObnNh0PW0y"
        b"ZNN1v8mXTb5sehPYtEabttSmF55NZm0ya0uGLSdny/vSliXeInCLZ1s82+LZFs+2FL3l5GzxbMvyF4UuEl80vWh60byizVd0"
        b"DIs8K/LsFbNeMWubS9tc2mbPtgzbMmyzZ5s92+zZZsi2wrat2DZfthmyzZBthmxbqtdivibiNXteM/k1Sa+59JpLr7n0mhOv"
        b"OfGaE28inUMB8W/4Gz+7bzj4hhNvzHtj774x7yfV/mRP/KTonwQLuAcTMA1LAf1GFiEu7Cehd3i2Y3pABnIwDfmAuKIdPxo7"
        b"9vUOZSWGBHwPD+ERPIVnAfGE3QjfQgbyEK30nzjxp/IHwZ6ABYjuyL2o7xsYgnswAdOwBCvwunw4/Pd3rnz4vUS4B2M8gIfl"
        b"w0c0HtEY8AiewUt4BX8oHw7/6D1UPhz+H/ohPA0IhR3+IBGMjDEB0wFpKEHQGeMl/Fg+HP6FeSjg9gEykA/4RmM6sR5Q9FTy"
        b"9E60PyO8VxE3hqJjRH0nxAz/ivwD3IOHAXeCwIClgLTGUsDJRLjdYtwL6IOSxrALYizBCryEH+EV/G/5cPiP5HsB6YDwP8hD"
        b"Ab1wG/r03YFfa+yHAY2DMAxFfbue9mAf3qmI+96FWGCVRFWcqJKvSr4qyqpkqIrKjBHHPGXkKRUF/L58+LR5pw05k2iMDlCE"
        b"uLAzCjsj3xkOnhHljHlnEl/Cb8z7ysh+SOsbgEEYhkkTikbuanwrYh/i2s/YDOH/jKPGalqqiagmolroatOrHYQa4mtMqCG+"
        b"xrzwf8ZDED+VPMUHocZmqOF1jc1Xw7Manp2V9qx8tcyqla9WvlqJao2s5VItJ2rJreVErdprD4LtQ5y2Tsw6MevUUCd0ndB1"
        b"SqkTs06wOsHqEv+X+CYgNqTe9Hoi6mUI2IJXENV3zshzMpwT+pyYH5EU/l84xu0DxH198CX06xvwNAxFjbue9iHe3uF/ghdg"
        b"CSKBDXZ5gwwNJDWI2UBZg2ANBDaotsH6NRxEictsdBc0CtZIbqO7oNHIxoORsSGNjv15ac/bL+elPZ/497AjmxjSxIkmoZuE"
        b"bjKviSFN7oImh6SJPU1KaRKziUtNiUV9RdjVuAf78Gd9sXXhH4UzkIMJyMMCRLY209nM1mY6m+lsprNZmc0kNUvb7Pw1S9Qs"
        b"UbNEzX4DmuVrlq/ZAjSztZmtF+S7oPECky/KflG+i/K1JOqDzhaHq4XJLcS3MLlFsBbTW4hv4W4Ld1u42yJ0C3dbuNvC1paD"
        b"fPsQ+9ni0mlRUYtSWuVrla9VzFZr1CpKqyit9mAry9uIbyO+jfg2wdoEaxOsTZQ2vrQ5jZcMuaSvnSHtYraL2S5Yu5HtnGhX"
        b"e7vQ7WpvV3T7QbC42nbr167adtV2yNAhQwfVHRJ1SNQhUYcrqMO26ZCvgy8d8nXI18GXDrvnspiXxbxMbvif5yfwFNZhC15B"
        b"5MsVIq7IlyQ3SW5S6KTQSSOT9kTSC0hSviSdSTqT1i/Jl6TtnWRPkj2dTk6nDJ0ydMrQKWYnSZ2K7lR0p6I7xey0NT427+NE"
        b"eOOMMOCp5Cn8FTzCPsSvKgE/wAPIwQQ8gaewBCuwDlvwCqLb7apSrtJylfjwL9NR2pRjmOJuirspE1JqT5mXshlSTE4pJSVY"
        b"yuZLOXgplqfUF5AL2Pe07ylegJRLJ6XMlDJT1iGlvi6SukjqoqVL2i5puyI/cwF7Ru55ilelS+gu78ldrOvyutwlQzct3Zzv"
        b"5ny3e7Db9G7TAx7DE8jDAqxD5PwndH5C5yc2So+Xrx4V9aioh8k9JvQwuccl18PrHuevh+U9Yvaovcd7Vg/Le7zp9NjsPQdp"
        b"9yEus8dbUI/6etTXw/keFfWoqIc9PTbYNffSNeKvUX2N6mtCX+PgNQ5eM/26nXXdvOvmXVfmdfVdV8p1NVwX7Lpg1wW7ztbr"
        b"boZPpf2UE59a8BtC39B3Q4YbhtwQ+oYdecNGuWFH3rAjb3gbvcGCG4q+SfxNoW8KfTPxr+Gt66YMNxP/5ilt5IDGQShqLEF8"
        b"EG7KfpPqm6q9abfetBw3LUAvC3odkl5O9BrZaw/22tC9Pml67cFeXza97oJe1vWy7jMVfWbzfWYBPovO7U5A0VNsweeu+899"
        b"DX4u7S0vWLdMv+XD75bvxlu+/wJWYD0gbULaUwniu+4WubfovOWy+oIFX7DgC5voC0P6ZA/4Hp7Bq4C0vrS+8DUf4xnEQ0qG"
        b"lAwpGVLSF0vq83Xdx+s+Rfc5/X0s73N59LG8j9d9TO7zyd2nlH+Jz9//Az/vmQI="
    ),
    "DRUM": (16,
        b"eNolyEEKgDAMRNFBtyJ6f3Almlbp0dT0AjHJrB7/Y8aGCcNngtecFihLrZKc3edDsgq5nHHBjh4cUJIlpJA7WHESIZU05wcd"
        b"xURT"
    ),
    "EXTRACTOR_A": (16,
        b"eNodyzEOgCAQBdEBGgvxAngsDkzJPZBeLbT8rlu9ZJKhUFlgp5F/OivhUaUQXicONW4ZnUvxsHgqTidl+4bS5nybFx4D"
    ),
    "FIVE_TOWERS": (16,
        b"eNo1lE1PFEEURV9NmwwxMcFEZQYYpxtIYEknJLI0ccFP0AUxcetKd/xOt9Jf1QNi2ODCMHFTvluHWZ3ceu/eV1NdUza3Mrwy"
        b"m1sl7KJ2UftWh32zhS++Nntr2+GN8BJ1qtrSXmhR2BG2wWnYMyttK8yEK6GyR5/iSLYjzAq3H9jahzmO1XJgl+Cr7Id2InVE"
        b"5pHNNOjI9zIDc7AnVGHXwnWyYiEEoUE1qBbVojpUh+pRPWpADaiYNMFRAf3ojAV4C0qhplZTq8MS5NoZtTMMRrQVWT0NCqjn"
        b"Re58IYzpzk/DsfYDc+TpI9NHpgtLUAo1LTUtNS01LecsnmtxReYK+4rOFbUbr5XCexlu0gdwIdymjzLcps+aJ3jKr/RgGduq"
        b"3W1w6p8q/Ab3SV9som90nTJaIaBC0aRJ4792FB5tJawtghHcCInacci1kw1yS406B598d5OGeQ2DWk9ZCVuqtb6zCEahRtWo"
        b"L+AKrD1i0hLWbsKmQkdKR0pHSoevwyA0QkAF1JN9Vgxp0vuZ3Qo5rCdMuBdqFmsWL8E3/1yOK1SOFjxsIGwgbCBsIGwgbCBs"
        b"4LCG9BXDg36m/gEdyLUcLXQgL06LBrSgAz3wTUSmR6ZHpkemR6ZHjidyPJE7EZku9GAA2RcwBAwBQ8AQMAQMAcMUwxTDFMMU"
        b"Q97nyD5H9jmyz5Xf1ihU4GSDMRVvrLefwgrcbXANGuGexQcW16gtf3Ec35/9SMUOascfzozt4C0z1Myftawu/cEq5qi5XYBP"
        b"WtQL7WqP2p4/uK1w6e+dPxx5Z/vsbN/+gkewBv/AVsg41Vg99y3I6lxhCxYX9g6lz6H3aoMo6CD99bINohDAU23mJ18sqS2p"
        b"lRhKFksyy00t+ypaKloqahW1A3vw/6Djj997h65NRhR0UTJcHZpuVkYHejCA3JINQgNa0IEeDCCm/waYx7g="
    ),
    "FIVE_TOWERS_CAVE": (16,
        b"eNpj/Pr/BTMnAzMXwwvmL/8BKckF1Q=="
    ),
    "FOX": (16,
        b"eNpF0U1SwkAQBeAO6dKAEGYKq3AJJ/IKHsEjyA1w5RW4BfcJCTOJluiqfW964eqr19Od+Yk0ctKNyEKCNiJLyfXcaYloEFnJ"
        b"mWntKaAzSNXZKwbAQedS9fai9+Sod+TDObE42Bs7B18jKF4t6MJ5INFT9LTTluxJMmExWeOUuWy5Xko12rlekZIme1akz9Iy"
        b"622rV5sNSICfBskTSSSS7MXsLSN2L+zJhB1GUtKXd37jRp1zIQdyw4N0pKz94EEuTk+OOpB38ovUGw4e0AIiafHIEwmetmTt"
        b"KfyTSBmISL0zkOiJdyhk8uTFHQce8adv9gfi5r8W"
    ),
    "FRACTAL": (16,
        b"eNo1lt1y2mYQhr9PHCjpxE6aGGFjQAjHnlx2fAfpHdh3gA8ayZEEH2k6MRi3iBO705mqu/ugo2fe3X3fXWF+7BK380fODTo0"
        b"/ti5U5RC1BnqrFM2MqQ4pDjsii8UX1A+MhUrzp3rcKzwKOuN6I3ojSiO2TCW6AOkN3GF7yt2qKaD5KbS+wBOQB8kYKAoGSkZ"
        b"KRmpUXWnzBA6mG+Fz9YqhooG9Qzs2VOePeUZpi5Xn+IE9BUFxYJi0RUTMFCUjJSMlIxUFCuKFcUaBOwB+wrlOMJe1qm85Aa7"
        b"LOOyjFsybsm4JeOWjFsybslYlLmlf68IjARGVv6dwhFt+zIWzdgwY8OMDTM2zNgwkw2mKlAzUqNCB5u098SMv8MFmRdkXtC7"
        b"6HoNcJFc9pHeRym+AdK7pHiJ4ZLeJb0r9xyliriXOh/aTXSpeI6uFP+Af8F/oAWuZ+iBGLwCr8Ev4Bi8VfzZPvux8z/bwmfO"
        b"P7S5TxWFn4CDmoIMzBQlxYqRClWD0CEDYlgTvSZ6TfSa6DXRa8m0Yo0KqIDa+StFrC/Iuv0UjZzfELYhbEPYhrANd27IVFix"
        b"RgV8oVNTYCM7+bsLGsWjXD0BqaJAFZ2aggzMFCUjJSMVqkLVHcwQUIGUQHHH2p286wxnigbVqNqyfcv2Ldu3+Lb4tvi2GJ7a"
        b"lXxrCGzkiQd7IvMvWStfiX/T2zHZoBpSFIfiGKQKszdsUAzBBBxGZgoXDcE5GIEUTEGm8KgYQ4wh1uKek/actOeWPUcoTsEZ"
        b"sJ6t3bN2z9o9a/es3bN2L2vPwQhMgfViUmJGYux6UvR7m0d/tNHX9nO0Ulx3+K64iYJiHv1Q3AEz5BgU3xXXqGuU+XJ8Ob6i"
        b"/aIjhRQDMJWjclX38igb8KjwwMIUPxS3YI5hrvvuZcMKmMoZqcAL9hb4niEGr8Br8AYcgWPwVlG2c/ksRbV8gB4UhXzVGA5q"
        b"DTbgUVHSq+jVigX2BfYF9gX2BfYFvoX4DHUHG1lp9BL7EvsS+xL7kn1LDEsxPIBHfXzzBXwBX8AXuDrgC2LYACvuvLyQK0ZW"
        b"qJ8CUQ8dmg5PbbS2kd6R/DDUisZ/A1XbO5aiofElkJG3UrwH0nsnv1XfFCvwosVfGXkPPshPVgUWYAmCwkZO5Ae6BguFGRQ1"
        b"OBSXIChKehWoGakZ8fJO6PXJ7BPWJ6xPWJ+wPil9SbFijao7ZSOOMMtMCEsISwhLCEu4LCEzISwhLCEskRfLivbQifsk7/ne"
        b"gMwBmQMyB2QOyByQqbBejao7ZZOWeYpP//E03MinVXDb4V4xl+8Rw1eQK+4o3lG8o5irYeS+aFGRK34DN/RugWWOxCAYu89q"
        b"GEvP1FxHxpJZAFO5qgmTE3etmRMmJ0xOmJwwmbIvZV8qk1bU3v+172fl"
    ),
    "GRAVEYARD_A": (16,
        b"eNo1zjEPgjAQhuGPthEGJ9lcmETcOjr4/2cFQuvmDwBDXGQ7e/3i9OTt5XJFA+9K4ISr2wMtoi1JBZwRlA6D3QGXPCtmudtW"
        b"eZCejCQqC1nlZo4ovqyNC9u/vGtgplSzmCDBvsVEGbSe+THd6u2kRPIh3r0k/WrUqjg7kJoLda4fr+ZPbw=="
    ),
    "GRAVEYARD_GATE": (16,
        b"eNo10EsOgkAMBuB25gb4AFSIiRfwCB7HrWFjhHABDylghsHHSuK6dlpZffn7lxkyEEOJC4AEzso/1YFUh+mUKhMBrHS4VjZK"
        b"NiGbuYCODpgDegqdECsJ4EAFRoAPuuIM8E2V4e5DW75ByABHTaMkc2McCT2Zho92gRMfyEjXaNdq1/JFPlAGOk132tsX8bKk"
        b"fuKi1AGvQ6/fef6zJ5lBhnbOT+DILqHAG9nwZp3iFF7ZwdF86QcaYoA5"
    ),
    "GRAVE_CABIN": (16,
        b"eNpjkGJwZJRgYHz+35FRioHpKZB6/h8AMfcGxg=="
    ),
    "GRAVE_TREASURE_A": (16,
        b"eNpj4GQQZ2ZjYPr6X5z5238AD+sELw=="
    ),
    "INDUSTRIAL_SUPERSPIN": (16,
        b"eNo10rtuE1EQBuDf53h3vUBDwSXhEpTbgkQUgxAi4CgFPAhFHsGNJUtLyWNQUELnxhKSIbELjEhaqDCJEyAVigzB2ZWGmfND"
        b"9Wnm/Ds6uzvwmLiHQBUt0ia5EbEZsRmxGZMEdXfXeODuABc0mRnPjIvKCnCJXMbbaB6YwYs4BWYxTGvAFWz6zAjVVY0sE21e"
        b"Y3UdL6uBZpoAc9pcMkJ1A504QWVLms4bHRcbE3LPK9vSsrNtaZOcdMkb0jP6TPaZ7DPZ/382JWIMmBww+V7qTi/xQRacMxaN"
        b"j2zuCuKqUTM+yWs/g8qxNNM5VH7LMJ1F5STgRto8FjfW6kTcgfJL3JF8drvGvtsxxsZU33ZgtNyWkZMO6ZIJKYmQDR9IYp15"
        b"ysdP9R0COemSHinJmg9sEMQ7RmIUnFJwSsEpBacUnFLopwsICcMKDisksrsUvFLJKSWnlJxShqSv6YaMxae6PYfGMD0Qf4ac"
        b"1S34YjxNR+LP6Woo5/Eu+Sl+XvflkHwTv6SMyL74ZVbGV7JH9CzTpT0yQiRjJGMkY+SmLvsPY9NrdYvVbTx338Wv8PFVrNnZ"
        b"Kh77PeMJQTwVX8crXQHlX1UlNeM+FtwfY9F4pKOnRpvkpEt6xH6sbzDZYLLB5Dqb66H6Cz/ihJI="
    ),
    "LAVA": (4,
        b"eNpFmX1Q1Wd2x59778I4Y5J/2ummSbox6irVjGRMIqwQMGDA8nLvds0Ya1zMSgoJ0ZCq1VSQl4sKwgQzmpouWsxKiju6VROM"
        b"pLgLLhiIMNWObhV5uUYhxiYR/k1nun16zvlwm78+8zzPOd/zPef58bv3qnvGNQdWO/esIMW5ZSDFvQOaA8+AZc6lxvFNYB5Y"
        b"qLgfeBzMA7Y5FZgD5oL5YAFIAovAk+Ap8DSQ6j8RLASLwcxmGsh0brn7Vqsvl9U8sFAxzWo6vloMUoCkp7nb2phihcLspqGS"
        b"ht00xNLcaIIkpLuLqpLubuqmwlZjgVzFOKvbnN0OPKu4o62ku4mApf+XVk9nSs8h/RytZLhLmp6BdAbSimRgIbeBzToDnxm0"
        b"mUGbGbSpSAYpwPI2Jcgq043qKhO7mWJwIZhZJSvMYKZUeMK5FdRbwR09T9nnMZ/F5LMwkYWJLExkYSLLxYJpIFOxWU1ki2ZE"
        b"MaxnCjlbKf2FFVZvJWcvUC+HQjlo5tDKKknIV1hCHiF5hORRKJ9CBfKYGmwVlkfYsB9YXpi8MNIRmUS+YkpDIoj9lM2fuklg"
        b"Zf9a5inX/zNUfobKarlw2XyRR2MNZ2sYzxrGs4bIl4hcK5ineDBxteKhxBfBerDBuXXS7TyFlV3HyNehuQ7NdVz4OveAqrws"
        b"dnMV9ly/jPR60n/O/f2c/oowWMSsi+Kb06ysQhEViqigkJANzHMDFV5B+hUelF9Q4ReIbeSqNlJoI4U2xs+mWVmhjRTayHgU"
        b"T4MUkAYyQTYwFWu6mEe4GEvFVHhV7iFbcVvzXsWLohCEFROa96rcrUVaD6+6cMIjzv2tXHEyyFRYYyXuc91UZCouaV6J/KUa"
        b"bBIltFlCfyX0V0J/JfRXQn8lNFZCYyV0VOLGgn/iXKkYfEphjZXSWKnrDT7q3GsUUqSANJAJ8hXWyut4eR3zr/M2VSSDp0EK"
        b"SAOZIF+RGpJ6ZYyujGssQ7MMzTI0y9AsQ6UMlTJGUMYIyhhBGSMoYwRlXHEZkyhjEgqrN66TKHNJISubqnjDrUwQS5s42+Tu"
        b"BWVzs0A232R05YSUu1UJcvYWZ2+5/w4+7NwW8rawucWtUM0tbm3IVpawjZBtrjCxXBFOfMu57UhvdwW6ud1FEitAtXM7iFTY"
        b"Kqxnil2g1rmdhOwkbyd5FZxVcrZLVlvBDiAhVdSr4qxK8mawA1QAiawWla0Ks6vYBmqcq6FCDSGKHUDyapGupWwt5mupHqV6"
        b"lJAoIVFCovGQCGcRziKcmaUDbmx2qXOHQIsbBw8/IJpHWLW6gll1Cgs56r6bLWfHXKFudrr1s3IVRbNecK7bJc2SZ+KiWyub"
        b"gR2+cNZhF3gb7PQFigpWlV7bFOgIDNtdYJdX84YKUO0CVb5AI6viK+3BUAFksxoxRQWwTROrRqyWVe33KwmJkhdFM4pmFM06"
        b"EnYTsltWb7vAHjb3YmlvfBWJowJUK/6HkLHZ+12gHpV6/0cwrpsN+Gxg1YhmIyqNqDSS3kR6E5HNrJrpoZnIZs7eBQfIO+Bv"
        b"zZZZH2TzPXCIs/dZfeAfTHzJBY75BxRtrH4NTrB5ktVJ/1Di3yjWz+p0gd/45kAGWOkCZ/xtebcKvglsUNxndT++Klbo28aw"
        b"HhSBV8BGF/gIFUWuYkrTFcWg1AU+9vo2FUxriCICNgCJ7JCQXJAPImDmrFRh0mf9mJ6dRfOs3yzfIwPnpHpE8a1unqOQIh9E"
        b"wGpQDEoVmzS909/RzU40O9H8lM1P/aSmK2xlIZ/6MQ3pol4Xhboo1EWhLvrrol4X9bqQPu8ndPM8Yr+VjooVMysL+Z0fVnRT"
        b"oZuOuinUTaFupLt9LJit2ESCOetBrMcP61kPmhe8ft8VWCsXOLtAQq/XXyiC+0A/NAyZIBvkgojCNPsk71mFifUhdtHrDxzD"
        b"MoVpXpT7y1JsJmRc8ZnXTzWDFOqn2342+zHRj4l+TPTTZj+FBpAeQHMAzc/Z/FxU0oGUvUR/l5AeZDVIvUEKDVJokEKDdDsk"
        b"w0pTmOa/+1Ed3WVWl0m4TMJlEi5zR5e5/svc0X+QcJV6V8m7St5V5nmVyGtE/sHrDxyBrf6T8Vwn/Tp2r6NyHZXrVL+O2HWe"
        b"wRvyCGeCbJAL7GxCfSoiikkiJ4mcJNKq32Bmw35cNxWrFSY9jPSwn+DMxIb9fRLuE2J/vsPcwzB/xcO8IG76ITWhiICXFKNs"
        b"jrJp1W8yAoXUG/H6JVFwSb2M+EE2B9XEiB9h08yPkD7CzEaY2QgzG2FmipfBBlAMShVjQVsVhECCYJT+RrE06seDtlkYAhoy"
        b"RvUxmlbkKCxkHEvjpMe41BibMcYTYzwx3p8xzMcwH8N8DPMxzMcwH8N8DPMxnMX8X4bKFbkh27RWYv75BNs0u7ewewtLt/x3"
        b"wdcUZveWX5Xwhgt8gdgX/l6wXPECm5Z+hynd8UmhNxRW6A7DmiBvwq/UhAkRK1dY3qTP0shJCk1SaJKQL/1UUFZ3Sb+L5l3M"
        b"3/VJGnIXla9Iv0fkvfjKzr7G2df+VrAUlIOtChP7Gp/fkP6NpQfT/bpZJ31wvXze1vlgkXz92aoY09UrrDbKVyNBCSGvgTJC"
        b"NrF6k1W5j81+xwcrfVZinWJlYpNCvveAemCb8vUASOQu/7yuFDOrJkVYExSyquJMUa8oUM0qVKpQqYpHRtiMsBkhIaJn1ZJe"
        b"CXYpzJmiThFOrAL1YJ8P1hCpqFJYQg091EhIJagGNUDEatmM4jMaX9lZlApRfEbxGcVnFJ91+Kyjeh1l6/BZh8/dnO3GmX4R"
        b"rFaYpd142UPZPZTdQ9m9iO3lbC9ne/GyFy978VKPiXoq1FOhHhP1mFDU+qB8SQzeAF8pYsFbYEJhPhtQaZBnolqRC8xLA9IN"
        b"mG/AvGK3D+7j0diH3X3Y3Ucr8v1TyzbKU/6VwiIbGXkjCY0kNMYTImxG2LQ2m/z60JeKJxPGFabSJCozqFOYzyZ8NjGCJp4Q"
        b"xTuK/03c44PNTKIZS83yxzzqg/vlD/0WkIG8S8i7PjXhCx88QA8H5I0iIQc5OxhfrdSE9+SddRp0givgmmJKvvQYBhRPhMYV"
        b"SSGR/kfZ7ACdoA8MgWvgBhCfh+QNfVpheYfIOySv2A4wsxoAQ+AKuAZuABOzVg75VG3lffnA7FRYK4ohxVTgE3AJXAE3ffCf"
        b"JKQDdIIhxZR8ETYMKKzCL+Xjs1Nhrlv8Tfm6KRjRhBb5ItgJzgPbNBMt8YQpQkyzhfG04KWFKbUwpRYm0cIkFOdBD+gDA2AI"
        b"XAHXwIzKqMLu/bB8lHcqxlXsMAM57MMJt33wiHzlOK8wu0ewe4QRHJFfPUd9sJUba+WsFYOtGGzFYCsGWzHYisFWDLZisBWD"
        b"rRhsld9VIn2Uske5h6Pcg6IPDIAhMKqYkh85hk/ANSCaH6DygazO+OCvsHuMCsfiq+k4OsF50AP6wBUg0m0ynhuKCc1ro0Ib"
        b"PttE89988EMqfMjZh8zsX+R5kbx2eRgMd/SsnUG2Y6IdE+2YaMdEOybaGc9xpI/T9HHZPKl4kLOHEn8FZPPXRJ6QJ/KG4ltW"
        b"VuEEFU5Q4QT9naC/f8XLKXlCDJZ+CrFT5J0i7xSXeopLPYXKKW7zNN2elikJzjCzM6ickV8TIv0RIR9xDx9j8OP4ajqOTnAe"
        b"9Cg2aXqHPLs3FHeASXdwDx2Mp4NnooNbOUvkWSLPcjlneTTkR694DX6CpU8wcQ5L5+Kr6Tg6wXnQA/oUZ4OWYP19CrqYYBdl"
        b"u0joIqGLCXYxwS7vVboLlS7a/C0Gu1Hp5unpRqwbsW7EulHp5h66qX7BFwV+o2gGlneBs9/z+u3lpnt5dfXyslJcAdcUNole"
        b"6vXiupc3Si8++/ybCb8Dv/fBizLrHoXV+4yX3Ge85Pp5Kyr6FCbdj3Q/rfRToZ+O+ik0ID30KuxSB/hc0Z+dgkEwZAj9qRuX"
        b"rwihP3OFCYIfsvqhKwwJHv5/6Nmfuyn5uBOkJuz3oUeIfMStDzUpUhMOKnITbFWgCY+S/qicvatYpXmPIvYY6Y+5bZr+mPvB"
        b"DwzZGvKYRIrYX7h78nksWBsS/IiyP3Ir4pCQx1F5XOpJ+hx3P3BQYWXnID0H6TlUn0P1J5wOJDRX8D44DI6CNnBcMU3INCHT"
        b"hEwTMh0POQ96gEmbs7nuO+1hrksKzeCgIledzXVPJhiso7liUFbz6EHRprBW5uF6vruohea7P+jZfCLnY34+9eaT8GM2f0yb"
        b"C9yAJixwg/L0CG6q6wXxM+tvAf0toL8F9LeAsgudPp8Cq7eQ8SykXpKctYHj4CQ4DTpAp2KSkElCTCwJn4vEUo/CvCzCyyK8"
        b"LMLLIma9iOkudhOasBiVxQxrsYgdAq0+9KRsisoSpJcQuYQLX0LZJdRbQr0l1FtCvSUUSqb3ZCokUyGZCk9x9hTSSym01H3L"
        b"ygotpcJSKixF+mnJ61N8CSz9GcSekfG8D/oUM2f32TTX+r/4AwqrsIzVMrcf6HtCMM2ZlV1GY8uovoxBKuQeUsTugMIKpdCm"
        b"wjat2xQKpWIilbH+hM3l5C2Pr8zgcqovp/pyqi+nehoqaRRKc5sT5EFJRyWds3SqpyP2HNIZjDUjvpqO4zBoU5hYJmKZVMh0"
        b"5fLCDa1gcwUhWeRl4SyL9CzmksVcFDORHYpNmpeNSjYq+j/ZRxX296CQyBxCcniV5FAohwo5VMhBMweVXP6AcvnLyZXn+rhi"
        b"7aw0H9L/AW9TmOYqBrKKvL9iEnny1LWB44oRVcljPHlUz6PNPEzkYSKPNvPwki+F3gO/BEcUdzQ9nz/mfHkiDeYln6vKZ8j5"
        b"eMnHYD4DyWcg+dgtEM0W8M8Kky5ArACxAp6sAsZagEqhJBxWWIVCKhQy3TBniplVh+IOmAmZYmUDCTOQMAMJM5AwA1F0Avkz"
        b"jDj9oBWYwQhtKjoU9mehaAGt4BhoB8fBafAxOAe6fOhF91DicYXd9Br3YKI4KwIbOHvDjc9+2Yc2gc3u3uxiHypn9ZbTX7uh"
        b"v9P/nfOhLU5/QQsirCKsHn5AErY6/RcCwy6F5SmqQZ0inBj1oW2EbHNZeraNyG1U2Ob+mLhDYdX/ns3t36NOEWEVia/k82EH"
        b"Kjuop/9LWgWiCtPcgebb4B/Q3EnezvjKKijqFRE2I2xaoQraVFQp9F9/QhXUq0C6kv4qka7EUiUjqHT671ICs7SLslXfo04R"
        b"YRWJr6RstWg2gH0Kk65Guprq1biuRroGE4pqsA80KrI1sgaVGlRqMKiwM/NZS7qiDtQrwmyG2bSyUSKjREaJjHLFCtsMswqz"
        b"irCKxFeSUIelOsZaR2O7XeEsGWs9aABNhv8DhdADPA=="
    ),
    "LAVA_FORK": (16,
        b"eNo1lE2O2kAQhds9UsZYCtgN18isc5cMoGSVQ2DYzmFg1pGimQMF3MZSBrPr1OsvXn2qV6+q+s92j+6LL50TZsITePafhI1/"
        b"FLYTSmCWEmeJU6iEXDBza4kVuYpcNYlrWSqcQilsifKEuTv5z84tQO1iUQutnwtHxJxr3KVYCC3RXpbGHcCLX4BayAXB/VJB"
        b"cG/qGdw76BB3WFqw942QmwkLUIOcy2tZ0nNJl6UttwHBuRUTVqxzhUUIYClELP2EBgSwdMU5vVpkUBeDuhQX0CF2U6Q9GNoJ"
        b"jbD3OXdE1EkUkYKIM+KM6QCypU/vGtszoU+RaEeuBUeQC66I16SjM2RxSN/tBA0/wA6xnRCEXDAwfaDuIz3ZmzDoEWWUwppI"
        b"j6i4YbklPTBDzt2SXlYxpm8SR8pHcmPaktM7K+7k7uSEStjYu/bn9Ga78jryP0I34QwuoANRiEQ9uV7RhboLYpd+q2dHz45c"
        b"Z8fTCa3PloO3ZhFLxBIpj1iETtiDk8Qep+7oLOTpffrpM3ZYWnAEue6KeCUacA6IAxMGCnQBf5O/gdFO/kP4H20t4e85eni0"
        b"Lzxja5aMGxjTg/4adyE7S5z6a5hzhjhDrMx5AyO4C18Rn7FsyG2Umzst3tCCve3RcCR6tZPKMHGBZeG0P8MBvMiin47lavtu"
        b"z4LuwdCBHnGHpQW5S+10cQ818xrqGuoa+8Kz2IMWSx4UsARygdYBi35BEfTCEfGkeYEdBXa0pMvKvWqBK6avJjEiahH/AFul"
        b"FUA="
    ),
    "LAVA_SKULL": (16,
        b"eNo1lFF22jAQRSXTxBiSBrCx/dWVJOi3S+jpgZ0A3UjYCWynxTY2aUKAJG1djS76uue9mTcayRyUVlP9WanAYybooEL1qD8p"
        b"1VUrsNFXSkWYEWaE2VNfdVcw1ZHA1XpqTc219Mn1qfWp9andYN5g3tJ5izlQ9zoWTHQCUpAJDKbRY5ACWxuSG9rOseBiziUw"
        b"VEvMHx42NyIw4qCR+o7pAjG1mCmxN108Jp7QkhBPODZh3YR1E9ZNWDdh3cTN1L/ae30neAATPQBDMAKxwFAz1Aw1I7UtU7ZM"
        b"2RLYEti2c7AQFHQWdBbEC1oKWkpaSlpKVipZqWRmSa4kV5KryFXkKnIVuYqrVMQr7lBxh4phTTvVSjAT7FF71BPqCXVoH/W1"
        b"YCV49VjrUOkjtSPm0ZsbwQnzhHnCPBM4UztTO1N7w3xDvdP57sxAbvuzDeS2DhP7LRy2AoMyXhWgbIMduR05QQkqwQRcOg1q"
        b"LsN29pEvcLWloGZYzbCaKTVTauI18Zp4Tbwh15BryDUs3xBvuEPDLg3DGoY1TNkzZc/d98QFBXAthpqhZqi5mc/2PV/a4MW+"
        b"p8Wh/Wa/aHDAPHhzI+Yr6kjt6JWrnVAn1JmWP/b3UrfBX4+Z4J9TnSv7N/NbsBJcqy82Z3FRa/3cdkLMkM6QWkitS62L2cWM"
        b"6IwwI8weqofqo+7sX+WHYCYYoAaoIWqIkj+WUvDgsRPIx3G4qBo0YC8wtBhaDC1GWsbMHDNTUAkmHjuBQc09nLlALUSlTEmZ"
        b"khJPCaR0ZrRktGS0ZOyZcULGShm5zOeWcoKgBrYlZ1jOsJxhOevmPEHO6JwnyDkh5wlyniB35/0Hz4BsFQ=="
    ),
    "LIGHTHOUSE_SPIN": (16,
        b"eNpj4GLoYOZnYPzwv4OZi4HpK5D68B8o0MH89T8AdJgKKw=="
    ),
    "MAUSOLEUM": (16,
        b"eNot08tu00AUxvEz8YYVIbSuIktd8J68ACBVCDZdskWC5nUqigpWHeJLLo6VyJPEzXDO/LuIfvrGczsnGhnLrUxF3shXGYtc"
        b"yqOkRgsd9PqLxOThbKTyy76l8leujJy0gBI8M49MeYa4/Eo+Smbck3IooYUOevBwsK2NmOJmGTVkWpHueS2D08LeyQEsuT/h"
        b"vUzEFeGLFu3mwRYot1q/+xdudBe3UMbGxF2Iq3RmZtiVlCMMRs3yOlgLlBwqqPVaSkNqSGvSlrSDHjwc4ARno9ErTYwHW96E"
        b"33Z6E+Z8K2EJW9jBHnrwrPOkEwzwctCr0bW4pZ73WtwK1rRgQ7Vt+KCtG+Vh0Gmjp/BJFqDJ2lrCyvgua+OnFFAZd6Q70sym"
        b"2P9QGD/kKYzK8NmotJG10UpjdNAz2JM8yZPORs0utfalMloGO/AQZzZ8a/hmzYp4OMIJ4oIVN9tw3ZZqWy2zgArWxozBGYOx"
        b"zK32cxESe2pFSC7kRjeLzI3B5SG5lAetSCn1vMSeYQ0xbWEHe+jB60GRmAawWycp56X6xmIqwNqjLElb6GAHe+jBwwAvW791"
        b"ZUjswdbGEQZ4htSmTKl2Kt/cY0gyrmQvdRP+A6dk5Dk="
    ),
    "MINE_BOMB_PILLAR": (4,
        b"eNpF2NGPk1d+xnFnjKK92Iv2YqVIrdrbSq22EpWyUbYaBkMMeBaDDRgwrAEDhnjAJGYwU4Ocrnc1XY1WVuSuZskEvBmvxhnM"
        b"4imTxgnOYsqk60jbKq242ZuVqu0/4vp9P7F69WjOOb/zPL/vOeedgch3I7+PHo9Evhv5A/kjeW3XHrKPHCDz5Ag5FonsjpyK"
        b"fi+QsGC3gt0KdivYrWC3gtcVvK7gdYNvRt6I7gkknHszcjV6IJDb0T8P5C75EQnr3pzWff7qn0Uis8pnIwej3w8k3GU28q1d"
        b"sUDCgtnIXwXJYlbGrIxZGbMkJnxM+JjwMUZxdXF18UgquhBIWJ4wlzCYMJg0mDSYNJg2mLZLejK3l7xFDgcSrjwe+SgYDOQQ"
        b"ORzIusF1g+vTwVQgD6PXyDtkkSyRu6QWiZxQfkJ5RqQM20xkI4gUyFvkEDlMUoFsBh1lIlvBGQUyTyZHfDJyPxojpUDCZKfY"
        b"ZhllGWUj94IlWQVZBVkOWQ5ZDlkOWQ5n7HnWnjl75vDMTQieDiS8PbnJyvcCCffM2Sxnswv8Ltgsb5e8XfKTXfaQfYGEcfNy"
        b"5tXlbZ23dV7cPIc8h7y4l9RdwvqSw7k86f1GJFLgV5C6wKjgAAoOoOAACg6gwK8w2XofOUDmyREyua1X3J4rbs8VtyeQVCDr"
        b"5tbNrZsLSRSFKIXySm18Kvq35O/IN4PfJ3vIPnKAzJMj5Bg5Sc6Qc+QiuUIWIq/U+dX51fnV+dX51fnV+dX51fnV+dX51fnV"
        b"+dX51fnVp373rNxUtzn96Qw5RyZ1P56szARyP5BlOZflXJZzWc5lOZflXJZzWc5lOZflXJZzWc5lOZflXJZzWc5l7stT903l"
        b"m8o31YU5V8ZvBFlWBFwRcEXAFQFXBFwRcEXAFQFXBFwRcEXAFclWJFuRbEWyFVlWZGlwb3BvcG9wb3BvcG9wb3BvcG9wb3Bv"
        b"cG9wb3BvcG9wbwDSEKIxDRGeXwOQ9y1pStaUrClZU7KmZE3JmpI1JWtK1pSsKVlTsqaDawrYFLApYFPApmRNyZqSNZ1YU8BV"
        b"yVYlW5VsVbJVyVYlW5VsVbJVyVYlW5VsVbJVyVYlW5VsVbJVydbYrrFdY7vGdo3tGts1tmts19iusV1ju8Z2je0a2zW2LUYt"
        b"Ri1GLUYtRi1GLUYtRi1GLUYtRi1GLUYtRq2pUdhfS39ttm22bbZttm22bbZttm22bbZttm22bbZttm22HQ4dDh0OHQ4dDh0O"
        b"HQ4dDh0OHQ4dDh0OHQ4dDl0OXQ5dDl0OXQ5dDl0OXQ5dDl0OXQ5dDl0O3anD76N/E8gfyB/Ja7v+OvJKj3uPe497j3uPe497"
        b"j3uPe497j3uPe497j3uPe8/B9Rxcz8H1xuvRC4FsqguzbHnF2yJti7Qt0rZI2yJti7Qt0rZI2yJti7Qt0rZI2yJti7Qt0rZI"
        b"2yJtT9031YWR+rL0ZenL0pelL0tflr4sfVn6svRl6cvSl6UvS1+IvhB9Ifrjq7beVBCGGAgxEGIgxECIgRADIQZCDIQYCDEQ"
        b"YiDEQIiBEANABrIMZBnIMhBiIMRv4BnKMpRlKMtQlqEsQ1mGsgxlGcoylGUoy1CWoSxDWYayDGUZyjKUZSjLDvcd7jvcd7jv"
        b"cN/hvsN9h/sO9x3uO9x3uO9w3+G+w32H+4jfiN+I34jfiN+I34jfiN+I34jfiN+I34jfiN+I34jf/45/FH0jkM9f/V5kZm18"
        b"MPrj8Uzwpb0TyD0/3YtuBbIZfY88It8MfkI+I1+MZz6cnF+d9MYz9/30YJyK/mQ8E3y9/ymQ0KjFqDVxqJNeIPf9FPq1+LX4"
        b"tfi1+LX4/XJ8OvqP5Cfkp+OZNqM2ozajtq3btm7bum3rtq3btm7bumOXjl06dunYpaO/js06NuvYrGOzjs06Nvt4kuzn45mu"
        b"Pbv27CrvKu8q7yrvKu8qf6T80fhhdIU0xjOPJ1j/dTzTs2fPnltWPjG3bW7b3Cfm+gb7Bvsa+8zcwNzA3BcGn43/dNfD8czQ"
        b"3NDccPwdg9/Z9TiQv9z1iGyRSQ/PlT8ff2tXL5BvB/JvU/mToPyFn15w2OGww2HH3A6jL2327+p+60oF8lPyM/I++Tm5R+6T"
        b"j8ivyb8EEtqO2I7YjiYfx08CCd1H3EfaHE0aex7I56/+z3jmK5fvK5fvK5cvkJ+R98kky+/s8jvl/2nrrw1+jdnXmAXyGZms"
        b"/O9Jt4/Jk/HMSwUvZQnkm8FPyVPyLJDwOF7a+qWtX9o6kC/I83H0LyKfv/rlOPpm5ET0A/KUPCMvAjkX/WfyC/Ih+SX5FfmY"
        b"PCJb5BPyGfmCPCdfkq/If5D/Gk8+d0ejG+Po30/kGXkRSCr6cBwN/lPmF4Gkog/IOnlIHpMn5FPylDwLJGwzkAdknWyQh+Qx"
        b"eUI+JU/JN7u8CCTkMovLLC6zuMziMovLLC6zuMziMovLLC6zuMziMovLLC57Jgg+IA/IOtkgD8lj8oR8Sp6SZ+RFICmbpWyW"
        b"slnKZimbpZSnlIfo5oSYE2JOiDkh5oSYE2JOiDkh5oSYE2JOiDkh5oSYE2JOiDkh5pzmnNOcE2Kvur3q9qrbq26vgr0K9uoh"
        b"+B+6DwMJr03M1jGNBfIikPBOxNyJmDsRcydi7kTMnYi5EzF3IuZOxNyJmDsRcydi7kTMnYi5EzF3IuZOxNyJmDsRcydi7kTM"
        b"ZYhFNu3y2uTBTn7vh+T3Ib8P632w7oN1vzPab+V+K/dbsn+6JGVJypKUJSGX/Qjuj9yPro2jb8H6lsE4kHEg43aJ2yWOZxzI"
        b"OJBxIONAxoGMAxkHMg5kHMg4kHEg40DGUYqjFEcpjlLcy4mLGwcrDtYBJA4gcQCJA5gdBOQgIAe1clArB5E46BIddIkOIXHI"
        b"4CGDCUASgCQgSECQgCABQQKCBAQJCBIQJCBIQJCAIKH3hEuU0FhCY/Mam9fYvMbmPcN5z3Bem/Oe4bxnOO8Zzut9Xu/zep/X"
        b"+7yTntffD6z8AbqHITjsyST1ntR70ttM6j2p96Tek3pP6j2p96Tek3pP6j2p96TjT0KQhCDpHSW9o6R3lPSOkm5I0g1JuiFJ"
        b"NyTphiQ9p6Rva9K3NenbmtRfEuQjsB6B9QgER1A6gtIRT+YoWEed+1EIjtosZWUKs5S5FHRp6NLQpc2lp3MhwTR0aejS0KUx"
        b"S2OWxiyNWRqzNGZpzNKYpTFLY5bGLI1ZGrM0ZmnM0pilMUtjlsYsjVkarLQbeQyzY5gdw+yYC3YMpePu4HGDx/E8jtJxL+74"
        b"dGUI5AR0JwyegCcDXQa6jJWZ6VyILuOCZcDKgJUBKwNWBqwMWBmwMmBlwMqAlQErA1YGrAxYGZQyKGWQOInESSROeoYnATmp"
        b"91Me5SlATk0HQwSndHsal9MQnP7/wcnKLARZCLLqstO5EEHW+8u6RFmXKItEFoksElkkskhkkcgikUUii0QWiSwSWSSySGSR"
        b"yCJxBoIzEJyB4Iw2z+r97PSn8Bac1e1Zr+qsps9q7Id6/6H+cnrP6T1nSW46F/ae81Zyjj+n6Zymc5rOaTqn6Zymc5rOaTqn"
        b"6Zw2c9rMeR053eZ0m/M6cl5Hzus4B8E5CM5BcE7T5yE4706cnw6GJM4jcR6J80ic1+YFcxcMXtB0IL8dR/O45HHJm8sDkncZ"
        b"8i5DHp48Lnlc8rjkccnjksclj0sekLxbkHcL8vDk4cnDk4cnD08enjw8F3G5iMtFCC5CcNFjvmTwksFLer9k7jIElyG4rM3L"
        b"EBQgKBgs6L2g94LeC3ovaLqg6YKmC5ouaLqg6YI2C9osaLOgzYI2C9osaLOgzYJbcEW3V3R7RWNXNHZFR1ctuWrJVUuuWnJV"
        b"71etfFvTb+vvbU0XNV107kUFRUuKEBQhKEJQhKAIQRGCIgRFCIoQFCEoeg9Fx190/EVcirgUcSniUsSliEsRlyIuRVwW/P2y"
        b"oPcFvS/4+2XBW1lAYgGJBQiuqbum7pq6a57TNSuvQXBtWvCRlR8ZXPfTurr1wC+Qydx17++6C3bd+7sO+XV7Xof1OvIl5EvI"
        b"l5SXlJeUl5SXlJeUl5xKyamUnErJF7rkN1fJp6vkiZYcVclRlRxVyVGVHFXJUZUcVclRlRxVyVGVHFXJUZWcUckZlSAoRTYk"
        b"25BsQ7INyTYs2WK0xWiL0VZgdMOp3HAqN5zKDb/jbvjD84ZDveGobjijdwy+Y/AdsN6F7l3M3oW8DHkZ8rLysiVlWMuwlmEt"
        b"w1p258voltEto1tGt4xuGd0yumVYywiWESwjWEawjGAZwTKCZQTLmJUxK4NVBuumm3wTs5uY3fQCbiJx05W66Urd9DfmTU0v"
        b"Kl9Uvqh8EchF5YvKF5UvupGLfpneMnfL3C1ztyC/5R84t/wD4BbbW2xvYX3LcVQcR8VxVBxAxQFU0K2gW0G3gm4F3Yq7W0G3"
        b"gm4F3YpPSQXkCsgVn5KKT0nFp6Tiv4sqWFfQvY3LbVxu43Ibl9sQ3NbYbY0t4bmkbkndkroldUuYLWG2hNmSXZamu4S34B9Q"
        b"quJSxaWKS9VVrMJThacKTxWeKjxVeKrwVOGpwlOFpwpPFZ4qPFV4qvBU4an6N0lVwKprWnVNq9BVvekqgoFMbO+AdUebd7R5"
        b"x0f1rrm7tr47HQwdapquabOmzZo2a9qsabOmzZqnVvMFq/mC1XzBahDUIKhBUIOgBkENghoENQhqENQgqPn413z8a9OcG3Ju"
        b"mNswF37yarjUJv/OCSNtCbg1/elX5GMyCfjeBMEH5AFZJxvkYSDr5sIQdQjqENQhqENQh6AOQR2COgR1COoQ1CGoQ1CHoA5B"
        b"HYJ6iOD/ALc5dCQ="
    ),
    "OBSERVATORY": (16,
        b"eNol0T1uwkAQBeC3rFAwV4CSJjEF2NyGSyGl8Zni9RaBVFRJOECk8ONumLev+vTmx1qNscI0LoE3HDATFenwAtQq1kprvDOR"
        b"ipRig7/QkDFsgFbsvLgVDfkX7IVkLBZasSOjL4RBZI1kjWSNZPV+bRpXCHfr8IrwsIO/tVCLNWFv0vtessJAxtCLJLyYNJLU"
        b"G5QGLZBMSu/on76JO+lwtclJfImzv+xC9vFbXCzO/IJH0uHTYqVUKc2V5koL7OPZ/Fds4o/FrR/rw2IjWj9kLxJh8QkCzK/i"
    ),
    "ORRERY_B": (16,
        b"eNo1kMsSgyAQBNflaiXy8P9/L0ZAbilOZJnRg9Uy0yugeOn6EvEizhCk6XviR6ALT7c6C6McCjQCSqQSqSQqiUqikqjsDHfu"
        b"sGNgyaOpl6WMg7hXqzNUhpVhHeK2CXQXw2v8iK7bBJSLSuOqYaWHDZxDv/ZN4F51e+wN4cnwfEJxhswus8u2HwClsCvsyhNi"
        b"bt4hD63sKruK0O7d7Dx2uBtdPxOrzdlRjxl6dt5+FgDFUwlUApVAJVCJCP+SkLd3"
    ),
    "PIVOT_ONE": (16,
        b"eNo11stqG0kUxvFyd0McECiMHVuWWtbFYZJlCAzMcvIM82IxzMY7GQIJzCwkCLQXfoLsZmU7sbt1a0t2HF9Wnqx6znf+yurH"
        b"qapT51R16xI2wjDuhiBehLAZ9uO2GMSpGEImnhM9DyNYDebxSzGGCcxgAUu4gmv4DrdwJ7aovkWhLQptUWibuUaoR3vCB3dC"
        b"EnVEDerQ0JKdMCRarUyT3RCaJDTDOtSgDp7XDO+jnvjI4BA+MXi0GtSeTRpsUqFpp+2LG7jXtQrPe2BwLXGeJF3wyDtrWUtd"
        b"caAKrTBQvRa9tGiiRfUW1VtUb1G9Rb1WeK09U86XskvKLiknSjlKymYpm6VslrJZak/Td5nAAq7gB2yo65Tm21xrm/Q2c23m"
        b"dsM7Pbjd8CH2yOvtsrITNqO22CcaxB3xUSs7tsSiLnNd5rq8rV1r19GStZNqGDfC2mk1iDfEafxcnEMBEyhhAUu4ghu4hTtx"
        b"xp5n1ed4M6x9qd6Jr1U9aoiR5s6rRNF5tQ41qMNfdj7jmChNjIsqRE4CNajDQbQjhnAEx8y902kvqn3QFRgzux5jAcu4CR7d"
        b"wAM8wnrieC85TeQ0kdNEThM5ZXMK5ZXfdV7dq0JBQsHKgnYL2rVICQUtFT8T7okeiJ4mHnkT42o7aooG+CWPud0xZcesnNDg"
        b"pNoET5hUejWMQyVMKr09a1Nbsi3eaMnU7sz2nHGDM1aKbdgRQz1wsQVNaIkRcyPmRsyNmMvYOmNJxmaZLYkK6+y8Mg7jE/Bo"
        b"+JMLyKEQIwZHDI4YzEjImMs0p1s6g3O4EPvxKXjkebqzC7EZTYXnTVg5tVfxq0igBnXLjXSDzkDpU3sZfC5NjBkJMxJm9hzG"
        b"MBHvo1z8E52LT0RHRMckHDO40Plm9olzHuE/WE8uxKren4mlzyk7t4/aWNSIvN6cCvPqtySHQrzVLiXHLEkvySurZ0oo7Zgr"
        b"xqIBBwz61iVnKKlQ2ifO97xXnyVdl9UPeJI4T+GPxPO8iUuqX1L9krKX3O6lPekT4add2PlW5KIWfRH+GBc8xiVc2/fSmTjR"
        b"07yucihgDAtYwhXcwC3ciW+22QmcVvEv9k37bxVvQGpf4oU4jCcwFR/isfjI4DCewVyMiEZEGUsy8jLNtYOu3HgTebRv77V9"
        b"dOv2EhkNDeq3YywGqt6xual4Btta0mFlx34i52K18hD+hiFkkCZWoWs/Wc668rr2T8CjFA5UoWs/kY6n6zfHyWCmM3TDHBbw"
        b"EJfiEVaFfk+8wtvElvRCtTYXXr1n1Z0a1GEQzcBXevUe1XtU71GvR4UeW/fZWpTCK/Sp0KdCnwp9zte3PwTOEXihPoX6FOpT"
        b"SPieS3iAR1hPHO+l/7OXtzr0Hk3sUX2P6ns8nD17bRzPe8HL8MKe5hxsz19Z8jJ8jr+J0/ha5FDABBawhG9wA9/hFu7EK5p4"
        b"ZYeeipGO8soL/Q+v0wFp"
    ),
    "PIVOT_THREE": (16,
        b"eNpjEGDoYOJmYHz/vwdIMfMyyDN//s/MB6H4wRQAj08JnQ=="
    ),
    "PIVOT_THREE_CAVE": (16,
        b"eNodzr0OgkAcA/DeH+5yLH6QCMZEJ0ZHHo5H4DF1AG4AXdC1FqdfOjQtCvRWAQWSFyU6dwXOiLYHLmjyHdyTnTvCJfYWN5IX"
        b"C5u8gnszWg0blBbapPSiLSo8aCvbMNK+6k0byf+5h4HZQQsjs1ILSie0YWVW68tnI3lx05eZP3kEOs0="
    ),
    "PIVOT_TWO": (16,
        b"eNolyiEOgEAMRNG2CBIEhXChPTQCQbIn2S4GhQZk6TLqZfKHzXfuic0zD8QV6/IkE8kdq7g84I3L4d1ISQowUEE0RVM0RVO0"
        b"mVY5G1tj+dsHwCcw/w=="
    ),
    "RAILS": (16,
        b"eNpFlT1vG0cQhnd1omCSInm3JxpIYX3aNNyxVGfXAVw7CJwmSJEyyL8wkMKlU1k/Qv8h/gNJ9BmuWMSUqDtKFMlrbGxm9iGR"
        b"6sHuvO/M7OySZx6Z96ZpjGITtEAbdIBTeJQepUfpUfZtE2yCFljGOiAFGXAgN6ZO9TqFFF1FNNQx1DHUV4a+3TKmQfMN7A0a"
        b"bNBgg5YaKJtgk9QtfC0kLbpumZ+03TarNqsOqVMM6WoVfSnKlNOmVMjMO5VkKDPmmTHPjHkqMoVH4tn0JgcxS0ydMbqM1I7U"
        b"jl4cFRwVHBUc53NMwlHB0a4jpyOnY7qO6Tqm65huToWcCjkVciooUsUHYh6lR+KRxHo5c8l5BTn1curlq0LHtWdGDhzxjWAH"
        b"yOqJObJPwDbYAbtgD+yDA/AUiH0b+zarHVaKnjG7YM980mT7xJ79D6nXo16Pej0q9KjQI2cvZrGn4XD9wNizcFTrKo5rubHn"
        b"4Uuyo/h2o6t4rbgIn6Rdexm0bMSeIioHYaCbnmTX4VeZjeC9/EIiGqCp+CDPXzACh3aJTdAx9iboA4twxo5ZjYNesb0Nen8R"
        b"GYibh8ReapYifCfXKIiSAkkR3so12lJim4poKMPPctN2gmHC5h2SOzFE/CKvIEIk90jupZD4puGdnmFKS1PqPQR9ZxEdkIJl"
        b"TOwz5jJjLjPmomiBNkhBpogzmwWPz+Pz+Dw+j8/j8xQa4evbR6ABmqAF2iD64nXM4nWs/R2+t38GwQ+Kk3Ak97t2Gn63J4qj"
        b"FU7BGbgAl2AAxHcePiaXii+JKP+R1yOrAVkGEhOfJ9kVFa6IXa02YwXFObgAkmUYXtm/FNEwRDJEMqSJz+FrTeyjsL4hMX02"
        b"Y3ALCjBReHMNbkCU9O01GIPlZgFKMAH3YBrW9PHdgDEowJ3CE+vbJQpQgij5Ud7MWimGa3ADxuBW4YnFBkvsJb2UZClpqaSl"
        b"Cckm+CZs3mO/l9+D+KZIpmw+gBmbM6rPVptxIHNicxqcI5lzPkVcRcOc087xLTAsUC6ILZjEguYrUlectqLrilupyFnhq8hZ"
        b"cTkVWSoGUjGQapUzDqSKZ0+a8ikowB14AAvFiNiI2IjYiNihLcAdeAAS0+/0LSjAXOGBNhghqxbKFkrFRKF9RkiyNhJFCSaK"
        b"ZeylHCzpIOkYnUuSskqRpEYvNcnMGz1DRiwj5th05jet7og5sijiZmzXmbc6rBxJTrv6GVyiVMSzbxHbMi9shM5aEGNd7F0k"
        b"XY75mAt4zAXo9+8CXIVk2+h/QaKfwbOQ7IBd87X2b0j2zB/yQ0/2jf6jJAdmfeNzSJ6aj8lAcawS/RqegFNwpoixHql7ZlQT"
        b"33NWz6n+wryyw/AfVjaU7g=="
    ),
    "SEWER_FORK": (16,
        b"eNo10EESgyAMheGgGxVIy/3P4LjqsaoVUJZW+NvVN3mkL05lkMVYkYoDDwoPkVFmM1Xa5sjmRDgRVp4QRCxvljdL6Jgckwcl"
        b"VDqV68p15bpSre0HZr0WM8AIE1hw4MVsrGysRKbEVFExmTATZloyLbm1dPvNejU2+MAOERLkq4vXbN6VobvDxJR4y0zHnxae"
        b"dJ5MhXuFe6WFff0Hd4iQ4Pd2wAml0t9f0Ds2HSteXrUlUBYoC6wEygKboZV9Adw7wcw="
    ),
    "SEWER_GEYSER": (16,
        b"eNo10slxwkAQBdCeVhX7vhU5sCkB16TnIHxQBjgEEjAC4yQskAFjhDm1u+eb06vfizSCoRJ5nhKVaMkxUZleeGGEVKGEJ0RV"
        b"jDQotmQsDM8zMDcS9BLrdSl1dWPKTcNzi6hHK1c1Ylb6OtImGigtw3ONaIg0fCTPddAgGmF9pOtNw3MVNMitxRYCdXKpxFwy"
        b"/lOCtOQKuQ2KG00lUCa3Rdoi7bBu1IwEKbH0oev6lJOkrgt6oE/uLCvXMWIOeNbet9IBuvCjjMhdMWkMjLBw1d4Q6EihDMCQ"
        b"OJM3dxTF8wVcQSG8R2+vhzgJH5AOj5TqqxXPZ+EcvVzG9pRciyegI1/oHeXV9uycKdgYS96Cd9E3jy3ZOdfGs6UCqcDCDSM3"
        b"9G5Y/8W6sRO+o3gPxaimf2MGDhLVkexm5RK19E5kRkhtTZ8gA3uJJnpbC4mmevkuxlLPGrhKNKMn/T4l9GbozVGck/2eSigu"
        b"QvoD6e4bJQ=="
    ),
    "SEWER_HUB": (4,
        b"eNpFmF1wlNUdxs/77m2deKENNIE1BNx8kcV640xtsWq1IxYVEa2ttTOdqUqQF8JHUMJu3KWiRiCSmM1kpg3TD2ml5qVpmzJ+"
        b"MW1vmJE2SJBAAklM6GI3N15w0YvOvP0/5xemV7855zzP/zznf97dd2fdLe7ZYJlzwirQCFYLMWtxUAdWgUbgJVXhMlAHTPJV"
        b"s9eArBAzioM08JNVYQ2wyWpCVBOi2h2VoZrdq9m9mt2r2a+a/arZT2gEFmkJ9iUolyBZ4oZkEBZHZvia7VcvxMBnERZHzcIQ"
        b"k0NMDmmyxnxLBb9RDZ0Q7hD8RrWs1bJWy1otkZa7Z4JqwXdpOZ1IUzON8jZGt2FfgWEFBiEtxMDbV7iTYca5enz1dEK4Q/CR"
        b"VrK2kh1WIlmJ5HZK306xDOEz7J7BkCF8Bl/G9agvgvWlAUMDhgYMDXS+AUMDhgYMTZyhiTMIGXCn4O+hiXto4h6auIcm7kHI"
        b"AFtr5ukR6gSfpZnHxpZlEDKCP0MzT08zyZppTzOPRjOPRgs1W6jZwoPZQukWHsUWq1kD0qAeZAS/QwstaOH5bGG/VnrdSgta"
        b"+ZC08iFppROt3IOwOGoGpsySLEuyLMmyfG6zfG6zfHKytCBL3CyXk6UFWQJmCZglYJaA33KngnVCPjSstdF3nLvHpcPvOXcv"
        b"k/e7m8P7hG3CA25P4HFdvu+awZQPub7gQeGjYK3g1x52J6R82G0MbW29ezjw8JL1SNa706HHGeFRDI9azW87t8HdLcMGtx94"
        b"wwaKbUS5kZxPuKPh953bRLJNKJ8k9VMon3JfBo8Ii5Pe97TBiv0QibA4WgceAT8Qbg49fAsEW/uR2dcJvkvPGp5wrtPa+jNw"
        b"ELwF3hYi1qLwdXAQvAVMkjNlEZSEiFEUHgA2mWcH4XVwUIiYjJj0xbqQdCHpQtLFtgWb7HauyNp+lwTdgp/cj/JVdj/A5BuG"
        b"A4KfPMTkIUaHMfRQ+gjKI6QWep3rJUsv+/Vi6CVuH2t9rPW5H6umcAB0C4vKCInvWR/H7Ge/fiL107p+mlWiWSV2KLFDiVsp"
        b"cSslspTYocQOJXYo+R2CnyZVYR4UwQHQDQ6DXiFCGaGMUEYoI5RqSPBcomQGndYQMdLuwfO2ts8Fmym2mWKb8bXZ2ivgLcH7"
        b"tmDYwtoW1raSeitVIvbbhnIbR9mGUrBjtifXg6LwX+Dt7SjbqbID+w4mdzLaiX2nSfYBG+3Gvju5JSwI3t5BiA627cDXgWEP"
        b"xfawtoe1PdTcg+RlqrxMQ/ZSbC8tEF53QSdVOlkTFicPgreFCEmkZnVi77xhj1Dq+j3MkOMoOQ6d4/pzXH+O689x/TkC5giY"
        b"4/pzXH+O689xjb9ITtn3S/DLJG9fLMGvkhP2rehxn6BvYcPNoZ/cJvyayXeSIfuaCY5hOJakQ5t8N7loX12G67K/mywLvyGk"
        b"5TuO8riNvumC34NhDMMYhjEMJ6dDP3lGiPGNJKelHMEwkjSEHvoWDv6IZDTp1NqoBfQjv/YX4p4E7xseFL4SPumCD8znsU2j"
        b"D5F8aMkeA3a+j60va4EFPJXoLROcSWL7UeOxDNSBRhf8M3nWfjZ51IA0qAcZ0CzEKGOUMcoYZYyyKqwGNcDWxhK9iw1HZR8j"
        b"xBi7jyUurAY1gl67HqtccNZ8twrecBbDWQxnMZwjyzm2Pce259hWyIBmkBWGkOiHkkc9MOU4OcdNuRQsjlaBRrBa6FEVwaqc"
        b"J+d5Js9bsaXADBfo7gVaJ2QF/SILJjiYYDUvUkXwo8VJJ+VFal6k5mTyvDo/mZwE/uyTnGiKnJepchn7ZVJfpsplqkyTbJpk"
        b"00SaoQVCI1gtxEzGjHyxGU47Q7FZws/im8U3awY/6Q2z7D6LYY7HTcgK/gxz3N8cNzbHVc1xsDmuao6rmifnPBvNk2yeGxPq"
        b"gE1eJdlVDEIdWAW8xD+YQo0Qo4yRxEiqwlvBUrAM1IFVoBGYoUx3yxyzzKeqzKeqzKeqzKeqzOeoTAvKtECwyWs+bqi32guJ"
        b"x4tgO9gFXhIiJBGSCEmEJJJksymfA20gAjtAB9grRCgjlBHKCGUkSRuR2ojURqQ2eyU/B9pAJEQoI5Q+2RZ8W/D5l7AQCVsJ"
        b"uJWAW8mylRBCB7AQEaXbOVg7vnZ87fh2sNFuJLuR7GbtZXtdR0IVIz+5F3snvk4CdtLkHPYcXcphyJEsR6Q8vjy+PAHznD3P"
        b"2fPcSp5b6cLQhaGLDnbROmEH6BB8lQJxC2QpELfANRa4xgIBCwQscI0Fcha4xgJxi1xjkd2LPFJFTlskfJFti4QvEr5I+KP2"
        b"lvlzEr6TDNjLNtRb9JjwVBgL+XBIeCf8UxIOJ/dLMpxsAZ3AG4aTu0IPbxA+SMITyX8CKz2S3C3lCPYRfCP2VhsCx4TrwFex"
        b"1y44E/42CUfxjeIbxTeKb9Re0B7ep7evSfT2/U0SnqTmyeRJHeV9Rh9zzI9N8oGQlu9v/8fxJPy74b0k1JvrU/AZuASugM+F"
        b"GEnMWlX4KVgcXQGmPGeGMTAOJsAUmAHzQowyRhmjvCn8RKgKx8A4mADmGyfuOHHHSSb4kU+m19ln4BKwgBeS94JPBF/6AjUv"
        b"UFPvuHEwAaaAxZ2gBXrx/UPwO1xk8iKTkxx6kh0mOdgkG00hmSLSNMppeylOCN4wjXI6ORn6ydPKMsP5ZrDPcL5ZRnNUmcM+"
        b"x35zVJkj9TwB5zFcZXT1xshfVZl7KFNF3+x+5KuUaU+ZvpTpS5m+lNnhGgGv8bxcs/fRmBAzGTPpmyX4yaEbuATsVr7A94W9"
        b"+xcxDibAlODtleQZ5axw9goPWIUHrMIDVuEBq3CwCn2p8IBVeMAqnK/Ck1XhmAs8UgscZYFHf4GeLfCALXCwBQ4mXAFeomOm"
        b"ljg1JKV/ICfAFJgB84L285gCM8DW9A/kJXAF/Fs4auE9JoSYtZg1dcmg9nhcAleASWqpWUvNWiS1SITPwb+S1HJSLye1sCDE"
        b"jHzq5aRe7nT9qbTr0WTaRmbXX5bjws+FendCa7czagIt5Gxxuv6U/hWbEHzpVlogXBOGmNTj5mH7Zelulr7ony8/0vPiMSH4"
        b"HdagXINkDZI1SNYg+brT0+MxAabADJgXYiQxkhiJP+adlBbsKPe4U8HvktS9huNJ6j6Xty/V1P0uHf5B8KMHWHvQlYSHXCfY"
        b"aN/CqXXuS/u+Tq1ncr07De4KPbzkMdcHToMzwgYMGzDoj7Njwl2sbQR5e02kHmdtE4ZNrg8sTnrDJgz6x+yjJPU0yqeZ/ImF"
        b"/2uS0l9JEdgBOsBeIWItYi1iTW/tlP572gVeEfRzyyMS9Lr22A52AVPqX6rtYJfgfftR7kcpvAT2JalXCfgqAfW3VhuIgE3q"
        b"T64XwHawS/ClX2PyNUZvuJvs50hKf4f5kS/Wjb0bZTfKN5l8k8k3mTyE/RD2QyQ7RJXDGA5jOIyhh8keJnuYPIL9CHYhL/gq"
        b"vYQX9gne0EeVPqr0IelD0ndD4lveT5V+2tPPjfVzY4JtpD/OXhS8r4SvRMtLtHwAyQB3O4ByAOUAVzXAVQ1wqYOcaJATDXJV"
        b"gzxLgzxLgyQbJNkgFzdIwEEf8H/11Oy0"
    ),
    "SEWER_LESSER_GATE_B": (16,
        b"eNpF081yqkAURWFiZkGlBRLl6e/bBdCG9ieMDfjlFqNV+5zei26rzD6yYlNk2YIAByihgho+4QuOcMqynCVnyVlylpwlZ8lZ"
        b"cpacJV8tTZZtybZkW7Kd4c5wL+2lQiqkIAXpIB3WNMtKw9KwXIfzXSq7yq6yqzyl8pTKUypPqTylWuvzG2qWmqVmqVlqlpql"
        b"ZqlZapb69YO8fT+LzQfksIUd7KGAAAcoocreWpaWpWVpWVqWlqVlaVlalpalY+lYOvVOvVPv1Dv1Tr1T79V79d4levVe4Wx3"
        b"li7SRYpS1BukYU17mE+OPjQ6Mjoyuu7o5Oie41ooYb5nev57y2G7IFtkiTNxJs7EmTiTnyBRJ+pEnaivZAty2C4oDAvD4v9w"
        b"B3soIMABSqiyzfIrfT9faKGDHs5wgQgDjJDg+txEskgWySJLZIkskSWyRJbIMrAMLAPLaDgajobJMBkmw6vh1fAm3aS7dJce"
        b"0kP6kX7W1EEPZ7hAhAHmN0zqk/qkPqlP6pP6pD6pT2v9+nyf//nz7oUREvztbgsWywsRBhghwRX+Cnd4wA9Mz/dAFsgCWSAL"
        b"ZIEskAWyQBbIDiwHllIq1zSfrAwrw1qqpU/pU/qSvtY0wB0eMH/26OTRyaOTR9c92Z3sTnYnDzt52Gk9eYM7PGD+QsPSsDQs"
        b"DUvD0rA0LA1Lw9K8LL8N6Rhe"
    ),
    "SEWER_PILLARS": (16,
        b"eNo1l01u40YQhcmWRXIXSyJgA7EoLnMcX2DA1Zwj2xwgizmWLjDTEokBgpg/s4r5s2D61SeuPlRXvVddLbpNRk+Rj96iSDiD"
        b"AlyEKn4DZ1AAy3lynpwn58lVDp1D59C5kNsHeWlQbk9uTy5hE0n0U1tKqEyiv2MidwZBkJJLaZuSS8llTJRhljFRxkQZE2VM"
        b"lDFRxkQZo2R4ZoySMUpGh2zrYNt9Dp7P4ACO4CRU8TM4gCOw3JXcldyV3JWcJ+fJeXKeXOXwdHg6PF3IHfA84HnA84DnAbMD"
        b"ZgfMjlGm6Bi9Snek5EjJKXpXyYldn8idtpy1zZk9Z/ac2XOmzdHljJIjz5HndM8ZJWeUfPO0Ud6C2RPYgwSkQhU/gT1IADlH"
        b"zpFz5FzInRGcEZwRnKOLY1Eo6FeEh+9JMEGBoIheKXlzlrsQfVV0ofJC5QWzErOSzZdsvmTzJYISQcleSjZfbnLbfGmbj/2q"
        b"AzHsQQIsJ0/DHlhO8viGTsgEqwxRTOSewB4kIHje0d3pd0d+X19jW6xiizyRJzIzIUQ1gnr9R/usEdTrn7FFphNSYDmT1+yl"
        b"Zi81e6nxbBi6YeiGDg0TNczeMHtDv4ZGwh4gj5FTYm0b2ja0bWjb0PZj1VNuOIAjOIFc0DNvOIITsJz+AgyUuGfwiIKgpUOL"
        b"WYuuRdeiE6iUtUClC+iQd8i7NY8tMpdu/UbkN5yA5UzeI++R91T2tO1p26Pr0fXoBnQD5zJwLsOqK89wAFSy6Fk0zwHPAc+B"
        b"cxk4l4FzEU4glHyuutINZ1CAi6Ar3XAGBbDcuyO3gVy4veMRT6EUzGXEZcRlxGVcv7jfLXKUuCCYkE9sacJlwkWw6A9nkckn"
        b"5BPyGfmMbg5/K4Vg8plNzGxiZhMznvP6m7Ocec54zngueC5saeGUFjosWC9YL1gvWC9YL5gJlDhKHCWhg9Ol87kaRjAJVfwJ"
        b"RvBYnA2OnCPnyLmQu+FyQ35DfkN+Qy4sBkfOhei+/tQm7uju6O7owi3liISakpqSmpIa63p9ocQEDYM1bKlhMGEWzKXBpcGl"
        b"waVhvoZ+DfM1zKcL4gO0oAO9UMUfoAUdsJxn0bPoWawcAofAhZxujUEwl3b9C3hZt7i0uLS4CCb44v41nQtRt2aqFDrhVfIO"
        b"lw6XDpcOXU/bcBfEBmvbI+gR9Ah62va07ZEPnMvAuQycy8C5DFgPTDTQYcB6wHrAeuBABg5k4EB0JXhwA3dQC1XsATkiv0VU"
        b"xlQ6Kt0NhNyIp9AIX+IfQhVbZC4jcsEWzWXEZdxcKleDUDKFJ9kLeWwwzwl5WHS2WG0I8pnuc/ipbsK7+s3odEHUwEquRO+O"
        b"RbnMdF84pYWJFk5p4ZQWTmnhlIQ7QBcWd/o4eOAuVCyq0tAI747FDeTC0Lt99D36IfwKm9jpc+CBG7iD2iBBgiChMqEyiZ6d"
        b"4UXWSXg/M1QsPnRfw9C7FHlKvxSXFJeUfin90uBp0QswsxQzfT94cBPMJcMlwyVjdn0ckHMsSq6vgkHQc61oQ2eLrgUh0uv5"
        b"B2jBY7EX9MzvjtG32OA3tILl9OreCtfYIk9kLidcTlultdWr+wd4RB0YBDPT+/wHsOhK5Degi01g1vlmbRMJIac3+BEsgm5T"
        b"w2SLRJ5It6khROfw+/0n/Ao39E4v6w+MYALzuiuoLKKncF8HZDIrEBQILpRcMLuQu2w5M7tgVlKpV/dPMIIJLIL+MRhGMAHL"
        b"eXKenGfR+pXW73+k1MkZ"
    ),
    "SEWER_PIVOT": (16,
        b"eNpF0T1SAzEMBWBZ7iAN658uXCkX4AC5BdfI5TJAwQy7lgsCvfDz2wzVN1o9S561LPIakggo4C0sJJEskhgBe1XAjGT2yj+Z"
        b"FDAjlVWVa3gCc0O99+aGo5z0IPIsL/oIzvoALqMKq+P4AOcmiWRSJWwjspBEMilgRtqdTySbi46k8ZwxaYx0Vp37Ohd19m5+"
        b"0qOE34l+DH58cNZvcNGbK660ko00V9xlJRvZP5prY9IYMfaMPVxp0DmzM9nnzHgY/+zdI96oe8SrrGQjBq7hy2PhR9CIgb2H"
        b"mbHOKX+YWLzm"
    ),
    "SEWER_QR": (16,
        b"eNo10jlywzAMBVCQbmJtlHSSdElnd1SRo6dIF5c+QLTL6TIIPv64egMQC01ZSrmFVqSUHEuRSu6IKhliBT5iIVKLhjPISDYW"
        b"FcQqk/yECnhJeiZ9WCtXtLeMOltUAB/dM+q5vWclKCWMqjbTqSVM+hk6cCN34iXTswRrw2wlCWgoSU16CYseaFg0x0bCymgj"
        b"O5O7DtgOErGZh8205IOXeDwjxaJfJ46WnNQ5wBBXjZNe4wxyXMAAcJcRvOJs1guSC5PApqz6F37AS9zAG/EpuO4MvGHjzJ3b"
        b"d9vnZCb97HBOZ/sqG9nJoafCXn4EniztuztXNFTybjuNC8n2q5wNDKAmjXxhSiPf9rSGVzZ2ZiRr30DGlMT2xL7Wtq/A1+KP"
        b"YlHHK3WCl3BmYqN75x+f3QY0"
    ),
    "SEWER_START": (16,
        b"eNpF1kty2zgYRWEpnkW2SHnekS2S2kWqt6YdYH0JH5JmmSTmS2M3gS+sHp0ScM/9AcRKafN18+/2bbOJeIcCSqgigkgQCdsT"
        b"FFDCktwtwikiJXeSO8md5LNBzyLP9l58evFp79Pep4yQqc4cMNtc4pEyycygbBXSoMyRcvfLteRaci25a+aumeuMeIeUDBaD"
        b"xbAuFlDCon9bWnbwDC+whwxyOGw2R8mj5FHyKHmUPK7Ji+RFMvgU1k97yGDx3lS/ibyJvIm8WzxBIVmYUKyLSSgIpUjpnKVz"
        b"lg5YOmDpSCW9XL10lsq7VFoqLZWWSkuVWrY/PmMk4QX2kEVctl9hBykSLAaL8RDbn4vwFXawhywi2Av2/gpBJJ56W9Nreu1I"
        b"Nb3m1bxGsrEXkUcEiynZrMkGfsXFlteqbuktveW1vIhlsSN0jtTxOhfr6B29M73T0mnptFy1XLVctVy99VXZlX6lX+kRL7AM"
        b"+v0Zv04J73CCAsrN9s+Cb3CEAtJesBi/VQlLywfhw96HvYjF6z+/b/+JSJHe3mBxsBhRRSR9WCOpOmIZOxJGwkgYCSNhJESc"
        b"oIBFn+gTfXKxyUtMXmLyEpPbTm47GTQZNBk0GTQZNBk0mzCbMJswmzCbMJswmzCnCV/i3/Xvz4Q/8AE9DDDC9PmlJtSEmlAT"
        b"asn6/+QcESSDZJAMsTpiERqdjWQj2Ug2ks2aDLG6JbSEltASWkIn0ol0Ip3I1d51+U+ghyEiJa+SV8mb5M01bx7k5po317wt"
        b"+h/4gB4GSMkgEkRS9d0L3lXfveDdhLsJdxPin/cP+Ak1NNBCF3GRvEheJIPFYDGsiw20sOi9Cb0JvQkR14iLvVTWK+uV9cp6"
        b"Zf1aFqI3OPygc6AP9IE+0Af6SBgJI2EkjISRMElOkpPkJDlJTmsyVc+Ss8eaPdbMm3kzb3aHhyd4eOQH78F7eJCHR45IyWAv"
        b"2ItlT/FHTQv3z6f4++Un1NBACx3cIuIhnl4I8bdNDQ20sET2InuRvcheZC+SiWQimUhmL7eX28vt5fR8jcR/zaeD5MHhD059"
        b"cOqIv5FbRBBJZQdlB2WvWl61vHqCV2Wvyl49VvwdMsIjIn7HnuLvkBGWxfdN/AIl9DBA2rvYCyt6GGCCJXnafF++jQtS2Yl3"
        b"4p14J97J9BO94BW8glfwCl7BK3ilZClZSpaSpWS5JtPJKkLlfhWv4lW8ilfxKieLmGFpOWs5azl7pbPXPXuss+qz6rPqs+qz"
        b"6rPqc+r8D18UWfI="
    ),
    "SEWER_TO_LAVA": (16,
        b"eNo1kjFuhDAQRcemAQOGG3CBFCm3zO2SYg+RC0TbpsuFIi0L9kKB5PyZT4rV08z8N2YtSyM3F0SC3F0j0sqV+CQ2YicOYvS1"
        b"4uJbkQ7JWrG7XqRn1cu37uyRtObkGwJCZCRydYQXFAcrEwZGhv/K9JHNkV+m6BQjZ6MPREucs17co6gAaBKY2Jx8VLxAAN6g"
        b"u4XJpXzhIOBw1jRPERWmLxDgrRRWCmvZcAWAJVeekBhJjKSSdGcqu7OZLcuMKKLCkpmRzNMzd2YInbgnBUUgWuKc9URU3Dj7"
        b"ZTVztrGy1U+u3oq+AkMrfi4fuBRgJyb8/INYiLVcdZZwg4aLNjO9TE9PX0pV44E9StXIO7HhjwM7McCtApuBzQ5vcFb84BaB"
        b"jdh1meKsLHkw+YrPqiIeyl2h1R9lzN6B"
    ),
    "SEWER_TREASURE_ONE": (16,
        b"eNo1lUly2zAQRck4CxHzIgfzDXRF74RLpYSZrmwYNJ65ekWp/9AAbW3H9t4e2yY4gAIaGGCBE3zuS/DcD6CABgZYMAUKa4W1"
        b"wAuWi8JF4aJwUbgoXNTt8tyXLsqHmtYaT719S12BETz3BziAAj/fWeCAF3zx3QusBEOCwcxgZnAxyC0jdsYqwR8ZsQgsAovA"
        b"Memo6xhxjDgKuntyFXQkOAq6WVALXoxEdJHJKJMea8/FeQ7Zk+BJ8Jyux9NPMyuIjMT7aZoF6gYuLmAdsA68E4F3IvBOBDYK"
        b"5AXyAnmBxQKLhbXYni6xXlBAAwMs+Jn0ArFeUEADAxyYk/n6O8tPLOuMICPICARW8CUoCAqVCrpCl0J6Ib1gVnApuBTSC+nl"
        b"evFhvDG/qyRUEuq1iUvFs+JZKVjxrJdc+N7QNXSNU2rXN3gwslwaLg2Xhku75L3eOy4dl85+nUPu7NeRd+QdeWexzmJ9rqKA"
        b"BQ7M7wbWg4KDoxskDBIEQbDqDvIGeYPzHMQO8gaXM+Z5OkFEEO+nOXISe7LRSfpJ+kn6yUt0UuK8PvcleN5QQAMDLHDAb7/e"
        b"U56uhQwKqKCBDgY4Bc89gQwKqKCBOZmwTlgnrBPWCbOES8Il4ZJwSfOwFl4gMhnnSf3KlM90ybhkXOQvIIMuiIKCoFCpzNet"
        b"CP7xtFwKLgWXQnpFVxmpjFQqVawbI4015U1ugse+npauoWtUalO+EPkw3k9zsU7Bjlmfd5sES95p1jmlzikJuuCLD1ezQaWB"
        b"2cBscAGDCxjc7eBuB9cxyBu0HsQOYgexY93tx2P+j3yDBDIooIIGOhiC5/4GCWRQQAUNdDB1B54HggPBgeCY//UXongKGphy"
        b"RU9FF0UXRRdFF0UXtcnRfchvcQXzSSPXCOS3OAuWTqPTlNAIDALDSRjyDHKz/ZZJg9wgN2xkcDHsbtjdbHKpHxZPyw4WT4un"
        b"xcxiZnGxt+51Y+lWQcdVOVwcLo4SjmN1uDh0joP0lPBcuMfFs6bncjwFPdaeZp5mngRPgifBs61f2/4HgBuXuA=="
    ),
    "SEWER_TREASURE_TWO": (16,
        b"eNo11suSm0oQhGHGszBCd6DX88Qn/IpeeOEwN10Q9E6H5htWf9BVmVnQpYnJfmZD9jPLEnLYQQF7OMARTnCGC1yhhArqbLH9"
        b"k3R51sKal8vL5eXycnm5vJxLvrkMWciW5lW+I9+R77LLxyHh66OAxaXQWegs1Iqt9vWxzLnXslfbqx0cHhweHB4dHpkd1U4O"
        b"Tw5PDs8Oz54uni7b02p2dXilu6pdt9rXx/IhSy2lllJLqaVSq9Qqn6DysSqddfYrXUdCmbAKaoKaoPbJa5+89slrV1y74toV"
        b"1664dsW1K67l1W4lZL+TZ0IBezjAEU5whgtcE9YBgwGDAYMBgwGDAYMBgwGDAYMBgwGDAYMBw7o9H//eKWFFDjsoYA8HOMIJ"
        b"znCBK5RQwZLQSGgkNKwbZg2zhlnDrGHWMGuYNcxaZi2z1oCtlnZruSwrvCBd+Io9HGCJ7d6/UmfHrCPoCDqCjqDbBF8fJzjD"
        b"MmdP3pP35D15T96T9+Q9eb/J00KvWOQDs8FLD8wGZgOzm5e+qd3ff5Lg/v4LLQzw3bLK7/Ieag8uD1M/dD50PrU8tTzVnltt"
        b"fZVRy6hl1DJqGc05bp3rS49eejTE6KVHL/1i9mL2snyvZbJjwtfHDgrYwwG+W05whiVh4jnxnHhOFmXydSf7MtmXScLEemI9"
        b"c5m5zFxmuzszm/0sZps82+TZJs82ebbJs9hZ7Cw2SogSooQoIUqIEqKEKCFKiBKihCghSohrwo9/79/Zv/eKBtqEweHgcNgO"
        b"O+hhgBvc4QFPGOEFE8wQ3z+a5TfWQpewxjZiG7GN2EZsI7YR24htxDZiG7GN2EZsI7YR2wpqBbWCWp7p19/B8tTp7HR2Ojst"
        b"CT0McINlpJ6up+sJeoJBbVAb1Aa1m9pN7bZs+SthbblpuWu5a7mr3dUeag+HT09PT6Onkefo8OXwtT2tLi9v9PJGL2+U8IAn"
        b"LB95Ip/IJ/KJbl7+9qz4Cy2sgtnws+85+/Kza5xd4+waZ9c4u8bZNUYukUvkEi1KtCjRokTW0aJECVFClBAlxDXhM/3X9Q8a"
        b"aKGDHga4wR0e8IQRXvBtPUN8f+aCckG5oFxQzjpnnTPLmeXMcma7LP18P3fMdszSv3Ad9DDA4lkQFAQFQcGzoCvoCrpi06Ut"
        b"WPGAJyyT7Xnuee557pkd1A5qB7XDVlvlRy1HLUe1k8NT1qXXPKmd1M5qZ4dnhxeHF4eXLG3552WrrW90MfVFbMLScs3+S4Ir"
        b"+ZX8as4rlyuXUmeps9RZ6ix9wdKtlItuhFfCt3wdouJScam4VFwqm1XRVXS1zlpnrbO2L7V9qS1mTV7bntpItZECl8AlcAlc"
        b"ApfAJXAJXIIdDNY7WO9gI4ONDILCGvQ/pXQKJw=="
    ),
    "SKULL": (16,
        b"eNo10btuwkAUhOGzpoxQ2CRALl3yorxJlIuEJapAQxlR+S1SBNuAvQYp6Q979jfV55n1FPbKUGbuSuRachnDBKYiI3mPj5Ec"
        b"lrCGwvCcefmCdHYTy1txW7V5JIeNUZKqC7ZzNakm7Ug7XRh70p50IB0uKQ0ayoayoWwpW8qWMlAGyo50hJOu41clvLg/nbmh"
        b"uP9EFvRVtprZvKcyFlJq1ukc+vRtHPVDfjU7MTBKqKCGFgJ0xoo3C3ZFTAO7gGAsDU/ypLv4yyNjykm8h8iU8p7yAR7l03iS"
        b"N+hTDhvjWUbuRwcviTPYf9SD"
    ),
    "SPINNING_PLATES": (16,
        b"eNo1zDEWgzAMA1AZTwmFXK3HytCBMQfpwaCErq4cl+k/yVGQ0FGAhKoJyJFmbJqBhbBc0SU772lQoxy3wsGf4my6QHbzUg57"
        b"ckf8M7msBr4bzMEjWCFfa0zTybQbXzU9jJuXXsZzB8tyU/V0mn7sB4lGNes="
    ),
    "STARGATE": (16,
        b"eNpj+vBfiunpf6YP/2WZnvxn+vafl+nxf6bvYB6zHMNXxk//AVMwEs8="
    ),
    "STARGATE_RUINS": (16,
        b"eNoBFQDq/wLs/6oD5f8C7P+tA+T/AvL/nQPj/46QDXQ="
    ),
    "SUPERSPIN_CAVE": (16,
        b"eNpj/PY/mJGLgfHn/xoGFhClw8jEAABWhAb2"
    ),
    "TEMPLE_OF_LOVE": (16,
        b"eNolyEsOABAMQMHHRqU3RxxWfJYVuppkECoZhE5yBNRTPfVnOPaI0xrD4rLy2M75eQEgcBgP"
    ),
    "THRONE": (16,
        b"eNo1z70NwkAMBWA719wGGAElYYWMcCPcCCyFRElDyS7kTigSf8kMaYwfhuqzn2xLJqGZtkRCkVsgoKWONyA52eBeZ1qAyAIE"
        b"FA/vmm2PH87TeWly0DW9dlYaycmg6oWqNoOe+K3NaMcKiHbeEDBZeHV+XdGwpD3fwMFGjDNXDSsP13+OPGho7b8JRB6BgN03"
        b"/AC6NWH+"
    ),
    "TREE": (16,
        b"eNo1lLtu20AQRdfZxkCA2BIpkkkc+FuSSm3+IqXUpZSBACZgGFlWdOOvC2zzKdmA+83eOVJ1cGfuHS6HD7dwG587t3A7fwkW"
        b"wg2o1ctcpV7mgr8AR7UAS1AIDWj9R+dyV/pPQgUsl9NbuYWKKywrLCssBb2CYuG+gitdvcBSYimJlzhLjlS5czkrLBW96tRr"
        b"/Mq5z26tU39JvQtwKdQ62ZXbJpx1ceMzYZtyhqWwo7hLUxJqlLZksGJLsVWxT1MWIBO2qIAKWIJyfWwotiek3kB8IDeQG3AO"
        b"OEcsI5aRnlC6syleSk2xAt/ANdCTTgi+cmdzXKg4xxJU4BpsgAXmeAMCRbuHmSn7uFRxT3yPZU/vEDOpA1c4xCtwDX5quwdu"
        b"5cBChAKUwKY0BBp6jYqvMZd65bKv8UHD3uK5cm+pmIOVUOsK7/ExBT68pOMOMaEC330vbHwnBFSgF/wsNCp2BDoCXfwB1sDi"
        b"el8MO/AH3IKA04b1DOvTQgxrir9QFu/TqQ13IJxgzuOUluKjf48fhrTkQaiAzRwYNjBsIK53qQOmbMpIbiQ3khvTczfcghrc"
        b"g78gEGhQNmxiysReJvYyxd8Ud6ga3INAz440k5ux7FFCL2hY+oIr/xTTF3xE46eYnnLwL6ATGlSDevDPMb0kFlimH6Bh5/8J"
        b"lluSW6afVVJZ+pU8CWsQKJolY3TG6BxnjjOnp7/bsxBQlludetpSehvXUoKpre6hwCn0YAAjMEuDpUG1TDnObJUr0/1NgnZt"
        b"GIQaVWOpKd6hWnqK/weTP0v/"
    ),
    "TREE_CRUMBLE": (16,
        b"eNpj4GVwYOFiYPz634GFh4GZG8j79B8AJooE5A=="
    ),
    "TREE_OF_DEATH": (16,
        b"eNpj4GR4wWDFwPjv/wogxfTt/w2GY/+B1AsgxczIsILh8H9mK6CSb/8BbPgSzA=="
    ),
    "TREE_SKY": (16,
        b"eNo1kj1yGkEQhZudkhELyCUhzuDMvpKPIN1AG8khRFzDR1DokIlWkQ4gQDBafuxoPG++neir9/p172xXm7PGDc2EazACY7Oh"
        b"PTlndl3QCCPUCFWjxvbgrswmqImtNGyKEno1AjWYCg2RhkhDZOG+CMuC9MAbW1czwYNW+GovoFev1Z3Zrf0W7miYFahv8B7X"
        b"1Y3ghQ1qg9qitkW9VVMbfEb9Q8YVGArL9M6MWlip1pHsov49I0WOmMf4S32n+E0Np/gd/AA5cqZ2Rl1QFyIXzL8F2tngX1yk"
        b"DVZ69Xus9Ooem1jtMHeYu9gWpNoHNSErj/KonNwT2VM7xBfVDpiHYrYFqRaoBWYGIoGZgWQgqQ1+gg6chQazwWzcCaRaFx9k"
        b"dvERPKum7SYc4093jNUpI93KMk1Je1ZDwkJKt5vRgGfVdMIZ2awLFjLrdLsJY8szJ7RPiOiktkIrzNKd7YU/YI25TovOCILH"
        b"9Ki+r017c/c0CB8gCB7lUa2G3dMwp2HOF+b0CXvQR4LgiXginogn4om0RDT6P0ZijEs="
    ),
    "TRIPLE_PIVOT_CAVE": (16,
        b"eNpj4GB4wcjHwMDLoMPIzcD08H8N44f/zPwMNYwPQZQM09v/zKIMEozv/wMA1qoMPQ=="
    ),
    "VILLAGEVILLE_3D_END_32": (16,
        b"eNo107tPVFEQBvCZcztjQVSQ92uXxQcomNhDZwkVVvwBFMZOSCgwQTDGgu2oNjEmBhsSO1pbE9Z9IY9d1l0eQslWbrAY57sf"
        b"m+zNLzPnzLmz59wjdyQd7ou0y+vQDlbCPZEOTyZEOmVBe0S6nC7SLdIjVe0T6WsxHwZE+uUlxgbkCslBWQxJkYRs+7hT1V6Q"
        b"CXH0KQyDz+QL2SJfQVJeYZUk65JeNyQyIhlNgB86HEdIpmQSDaZkB2MpaYv6ibf0UKbQ0pgI1hwXjcZE960eukXLltGkaMWq"
        b"Ogg2QgdIg2Pb1iFw4Wtq1Zrei/62Ge0E86EXLIY4+ZaskndkjXwANdbVbdu3yKl6SzG+ypktYOzcsLv6h1zaSrgL3vs5hKzV"
        b"NW8hZzn9SeKoplkLeSbzjAot6kgW7EpzpAAajBqMJOwCvSEqkpKFIuuKLChyJsgCbVEEt0MljlBesjnf05gKObawZ1O+DeGX"
        b"UyZ1MK1HpGbh0HZQcGQv9ABkMOYELyj7zvsqFTtHXcUuwbFN+uO/56DqG+kzcRxOzRZRXrOlUAfLZI2skw2SJpvgxFepgYaf"
        b"ttMk12Q+xDyKfOlT/w/7Fs5YcOEndmZRt0zrHljQC4v6ZAYRbscRGI0OSIUck5r5l7otZRDPBHVyCi61TCrgn8YFnSFmiSyT"
        b"VbJOPpI02SRxE+DQ/GaMRv6iIfY5JLNaAm80Tjb1BFyDYZ9SJCUwS+bId3TtFyvEUzJ+lM6Wn5Pzzc8wSrA8wboEpwDfgiTX"
        b"9Kuth6AN25NknyOsS5FR8oA89ltcsAh3epdkSZ4UgTKpTCqTt27G/GuNxgXXwmmQpt+q6Ink/Jt3/iJ66lN85gSTE34OWXCF"
        b"sYnWWIPEBZNSI3ETk3ztM48KpGj/Ad9PGmM="
    ),
    "VILLAGEVILLE_3D_END_64": (16,
        b"eNo1079PU1EUB/Bz79tE+Q32B20BhdaNTja40NU4MPofkLgxuMPmCBNOzMbBuAkJAyYIxjjQRKQ/oLa09Jehho3teL7vS4eX"
        b"T+6559x33r3vypAU/LDIsHz2D8GhHxIZsWBMZEw+unGRcWOUjIlMStJPikwP2PXTIo/lPeYisoRgVPZ8XGRG+pZtfHAhST8B"
        b"qj4c1X0UNEiLdEgXJOQT6hKsS1hdRCQpVRcDD5CSZDAl6+gzJXeYS8lqMEWss3nZQGcLsoKCRckHT8TVdC6YENfUqkuIu9ak"
        b"zRmnfgQUQEv7tpiR9jPi2pqzz3Qd3bLFjF0/BfYY/EqOyDdyTH6ALut62redMvBFIbbKjWJbXV+x1+4fudVDOw7ju38k/kzn"
        b"fFn9uY76IglHs/ZYIAwWOSoNmEOwpEv2hFRAlqMsRyv+N8jfE1yQS7XVw7oyC8rMBOcgP+ACvPLX4QjlFd2xPQ25Ji21rA3b"
        b"Bn9pNEkPbLoG6aqv6R0K6vrO1UEVc4a3givbeVuloQu+BzKgqesINvUtwPlZZsuOw2jrHsrbuo/Mth6QY3JCTkmBFEHXVumC"
        b"rEWMHFkmu+RNYEv37Btq6v+yAAd3o8GYbLoL8NGOMpiULYxwV+pgLfhDGqRJ2mp/al+uQJgJOqQHMv6KNMALHxa8JvvkgByR"
        b"E/KTFEiRhE2AmtrNWAvsRRH2GZFtVwFfXBjM2YcZyyBqKWVSAdtkhzh0HbXLFaZU7SiNDtqNyi3mYiyPsS7GFGBbEOeacbvT"
        b"NbCK7YmzzxnWJUiSpMi83eKS2kVe8b/IGSmSMsgzmGcwz+DL+7nAeCr4y40sySFzQUbt9zaeY7RoKZaZZjBt53AGljCXHsxl"
        b"SViQkVkSNpHha5/ZqETK+h/HfxQq"
    ),
    "VISITOR": (16,
        b"eNpj4GGIYtRlYLz4P4ORB0RVgKhL/6MYuSEUDwPTZyB16T+QygDKA6kKIMWsxCDHdPk/AI5iGEM="
    ),
    "WALL_HOLE": (16,
        b"eNo1k8FO21AQRe+zkV4TYidqu2gR4VPgd/gM+BNYdUtW+ZUumxDcSiSOCQ3b6cw7qWTp6F6fGT092RrpTo10riHNpQlo9FPf"
        b"pFbX+hS40SjwR1P5c1HNwZXSylSNwHkgkVI1BqdyAhrQBjJKRskoOZS1rdI4UFav2flMCswCpdyQNv9TivSCGRiDUibKk5Ij"
        b"dZgdZofScfjAFMwCp4Fy6sFu5Xi3B2WlD7vxu6m2dqfBHI96Dyx1sGpnT5F2tiAtSOVdz7uesqfc2z0oW/Z+shfQBS6qlVUD"
        b"aSC9eSpIgYP9lg8c7Zffm2MFypYjc0c3C86i/GA8sAbPYANOShdImAkzYSbMhJkwM2bGzJjZlXqiB72CfeAR/KB80g70gQVp"
        b"QVpqC7xs/KPdgpLuSWV1w7LGt2xBUZakMt4y3jLeMj6lnPpX/mb1zP+Ag9WfKb+Ar7qNs3yXqr9WX2LO/UcYrL5y9GBv/wCU"
        b"elPW"
    ),
    "WATERFALL_ALT": (16,
        b"eNo1081u2kAUBeA7Y0IWad2/kErtovAGeMUrdlGJ1+gblF1jqQtL2cTqgq5SXGL8R0kaWAApvb3Hh7D5dO4cRtZ4LF5uxH6B"
        b"DJ1xImPpiHSlj9SVATi15MAxDV0HROC5TOQNOSc98JUkHCZIIZshmyGboWRMc5KTkjRkSVbkznAz9a4nrtSJbW/EJCGF1YwS"
        b"VKxUXKv1C4nJcXgFGq41XGv0G0nIsdLuudOB8+L2ei3Go0buVNxBx3Z8Rh/pn96IAzi6lnY4sjNzyiHwYMA0YBq6gHTICYg4"
        b"jDiMOMRm/rs9xEb9VF+4qfo50y3Jn0jBgmnBVDCVT7TDmqm2tAbe/VR/r6W7V//HDrIkFciY5iQnBSlJQ5ZkRe7Ag511BSZM"
        b"l5KT32QFYqZEClKSiizBNdLauCU5KclxrSYNSNlM2UxZSVlJWZky/UBzw+HGhlMwkwVZggxpq6/sQvidPfWe/AUxU0L69ro8"
        b"rk3LyG6C3+snOYAxaf++txeuICJt89GGRxREpF07cGtcsJ0GYl/qFgztchoRcPaFb0G75mxtB0bAy0cxuvISa2eCg2zJyYIU"
        b"pCQ1SFlJWUlZSVmZSQYy8EwuUQEViEEon+WXBq8tPWhwbnuuAW5d0GPqMV0wXTC9ZXpH3pMP4u3z/g+vriWC"
    ),
    "WATERTOWER_SECRET": (16,
        b"eNolyVEKgCAUBdGJB5W2cYUIWl/b0LSv65O+DsMQuFhZXt2TpjzpOonY5q/IdjJdFpz64xVJNNnBw6cB8tgX1g=="
    ),
    "WATER_PYRAMID": (16,
        b"eNolzksKwkAQBNDqZBMQJeBnDDEGEkdjktm78T4BzyuIrvzcY5yeWj26aaoLDbayBlpUpJMNcMCSNOQiBrCY6WRhSE1aYpUj"
        b"blIBJ9KRM+mZ2TOzx1UzB2YOyKVQDKeaWBK/jyw4sqDDXFZKLO9Q6okLXQzk7SexkK/PlF8kefiFfHzy9HnYJK9IWiKTu093"
        b"ZI8p8AcaQSSe"
    ),
    "WATER_WHEEL": (16,
        b"eNo1zkEOgjAQBdBPu4UKeBG8jad0Z0KCJNANHsZWqwcY/zAhafI6vzOTImBBDQSsRkRjdMAJk7FXLasWvD3Qg2d/63GtGJ5x"
        b"43iVZGQLmbiCrGwh0bhUDDNbemUxBg2LhT/ZOOdeMuMtJCIpz4MsLnHuKy7L3ZiNVflYWBhm8TU/mBRdRnSLbzCiKJtVA7/l"
        b"g4XdwcK3P4zjaXs="
    ),
    "WATER_WHEEL_B": (16,
        b"eNpjEGTYzCDIwCDEwMHIy8D46f86BiD1GUgJMTC9+X+A4cN/pnf/ORg//gcA3QYO4g=="
    ),
    "WEIGHTSWITCH_TEMPLE": (16,
        b"eNo10rtSwkAUBuBzsOfihWtAwd5nw87Sx7CzdcZCrUwVoFocIHkARwlGB2y8PMF6/v1N9c2//5lkk12pSqyRSFWmxGlPpMZU"
        b"tzQSaUiC1JAJcWROliQD+5KCQ6YjudSuSFPOkJplCiMtuSYJmRBHFuR/MjyszQ4MyQis9ESkI2PsuiMXoBuSvvhHrYOEpCQD"
        b"az/WNnhiSknocnY5u5xdzm7DZ268I6F78zdaBQmTY1oyhZHCX2Gx4GThb8k9icm0pAZmxHHRaQvM9YA0wUobUtnadtfeONdX"
        b"X9nZJp6BI3PwaZ9ifLH7sTcUYAZ+S5ztda9nZ/QO7vQbOBDZ//wAoYvkgYsx6NvZ7kAY6XOkb1djCxZgwG7A7tgO1RaHZERO"
        b"7RYEHMmMP6sM2zw="
    ),
    "WELL_2": (16,
        b"eNolzEEOgCAMRNFpuwOjxBPiSbyk1yAQI2xroaufN4tBwEMRmEnAsURFMwfPBqr6kKmtcLOxKH+mOrPUXcM19LJItLOusuPm"
        b"V2VeN5XkOZG56g+mCTUE"
    ),
    "WINDMILL_CAVE": (16,
        b"eNoly8ERgCAMBMAjeTkjggz23wZFqSgNBCb32tcio+oOnKSQC002hM+qJoSfDEeeRTd5SXc0rnebHiQ5E2rUGc8="
    ),
    "ZU_4_SIDE": (16,
        b"eNo1zU0OgjAQBeBX2IClGH9JvP8hxATPwBEIMYpgpDRq3I0zTlh9eTOvU2zgYYENJmRCkLTFEQuhVColzFjFATtuWqFUKmHP"
        b"Q94VPEyE1PyTVRxjRqr5hJnI4yB8haApUGIKmBdVWMN8qOWD0ZVKTBTdGK9w6mYavIWU30Z3rfTMSNHAHz0FL80HTQgUW5zR"
        b"U5zhhFZoNHlclIFip0M3p6AkphMyIddKrpVcK0tNK9S8+wFz03y4"
    ),
    "ZU_BRIDGE": (16,
        b"eNolzsEKglAQheFzZxYRtg0KVxFaS33/9zBvSS4KISwv6ANM93hXH+dfDIM9Mt0ARzwlIyfdAnmiQK1noMQkBQlyIYyutTFG"
        b"5+2XCHIltcbVWUVme8gBbrFeckgT493kZh/x5CstCVw+8TYvC+lkJj3XsKK7+OCL9LHE65U2piVGWZkSvPIHXXFSDA=="
    ),
    "ZU_CITY_RUINS": (16,
        b"eNpF1EtPE1EUB/AzZzYgqBAM8lBoOy2UPoQiEBLduDF8AD8AiRs+honGlEKNK1cuIG66cs1H4C2Fglgf8YXulAqur+d//0xc"
        b"/fI/58ydO7fTkXap6FWRSzKvV4hPC3oZVFj0Ix0sdnKyk5Od8pDpIZMfuS6PNC0y+J8RkSHp0ohkRBJS1iyo6qhIkgmMkRzJ"
        b"gwpGUpYuyJIxkiM2GXEkYi9iL4p7/kZpu3sClJmeY7EM18zIEorAp/thgiRJhoyQUeIn58IhkZx06wB4GaZE8nJTS+Cx9ooU"
        b"pE2HwSCKBetNEJ/8KkXrTZAS8MVbZNx2bXewtt4UKTGBYZDVfpADk+xNsjfJp52SlaCP9INacF1kmsVpphn2ZuQVisAn9IId"
        b"N2YnaMyCPdcVUwTdoM5UZzrgyIHrJc/sdw8aLDbcA9uZsagpULMNBofWy5E8WNQkSYEqLj/k5NF/kiRFbOStK2NpkACLMUmS"
        b"In6yyl6VvSp7NRZrLNbiol1wbA92m0xJ8M490kEJmkYfsfTBvbSfKvjsRvSGBF9cAnsBCZIEEXpfbZUs6LXXLfhmD+3xxW8s"
        b"nrhacBt041xOrGj8dCvBFJkmM8BP/nbzeol0kE6woO0SnMZUMNLiZIuTLU62ONKykXbRdZfVz0437A4n5AeoBd9Bjx473WTa"
        b"tM0fk3egm+lipA9scWSLvS0Wt1ncZnGHxT07pV2n+9bbc4qXqE72QdGmjVnQcG36FnRZxdMgh6AHxSP7OZpOm+4JLm+6pzEH"
        b"oIylm26ZxWUW58Ijpx/cmr2xRlk9S1j6k3uByTM7rN9gQX+Ri3Tq9Jy9c/b+Mv2NU4Wpoi0XXrFv5B8XXiVd9hk9I+fAF3vt"
        b"q9FwYZ/9KTdALVh3YT9Tf5zu2AbDARYHWByQuygOCo4uvCE4SI+lIemxg8aHKrQ0bMUdskveOPvctWEywWJC7tkJ2sfPkyIR"
        b"RyKmNFPaPnm23Yxcw5pgl9TJPrGdjRhbZJvskF1SJ/vEX+BvNMo0ypRlytrX+yPwxZysBZ6yvgdL6tNqjBXz7OXZy7OXZ6/A"
        b"XoG9giyT1RjrFeUpUpEjRfaKcW/VXhaPbWncNtgAr3GsE9wuOHRhSZJ4vpKMgUmJSJrMGv8AXzVZJA=="
    ),
    "ZU_FORK": (16,
        b"eNpjEGT4zSDAAAAEeQEd"
    ),
    "ZU_HEADS": (16,
        b"eNo1kFlywyAQBZEwAgblnk4pB/MRdARXUr5MbC2WPghDh6+uWfoxhbmYT3sxRuHAADwIIAIBCYyKL2uNcaQ4UhwpjhRHiiPF"
        b"keJIcaQM6APegDAgeGaemWfmmQWawczaDOauiAiRWUSICNE8tCmsCOcKm8K5giAIwrnCucK5CT2hJ/SEntATekJP6Knp9c9G"
        b"Usa62T3zVMK6V76WlYL/aiqZFQFEIKZb2FzYXKlWqq1B/6VA/6XbWdmZvcFB86A6G77LZb0+9Mz9AtaGH7vkfiver6I2t3yz"
        b"m2IGd8XObM8PFd5UBzgryiNXe+by5GRfYMvlL2s1UHkqTxUQAs3QmjcwA329fFRdiawIntBMVGNDbX6Uast/Mw/CXQ=="
    ),
    "ZU_LIBRARY": (16,
        b"eNo1lGlu2zAQRknpAv0RO5RsSojcG7TIPXKzGAEKdbtXtrbWQm05hDrDZ/16GM73ZmjCtrkxTzY3RnEwZmce7Q7swS3IwTVy"
        b"BKXiTK+2NyADhTGOYY5hjmGOYY5hjmGOKY67OO7imJkxJcPL8DKEDCFDyBByhBwhR8gRciIHgTPmaJ7tJ2M8gkfwJD2jPYIn"
        b"WZAsSBYkC5IFyZJISaQkUm69Wl+ioqq26iGRNztRfd7wA/wU2Mv6aL3iDGp5M9utuijCg0JxpvomGwS1PHnEEdwpvsuVBF+T"
        b"ytieKT1TevQevUfv0Xv0Hj3gBbzA9oAeRI9V1AN6EK8AFTgpviSxulcMXGnYqgfFyOHEPoUDGfCgAKUiXn7iEhOXmLjExGeY"
        b"ZLsHBajASfFbq5l9MxtmNsxsmNkwM3pm9Mw9F7wFb+FBFpILySUmkzepujUirMk71fv6S6s/oneKs7y34InqPpHehZ6iV5xB"
        b"jDT0GnoNvWbr1bYFsXq2f9ekRWgRWoQWoSXZckHFpIheB/Q70ShiFRgWGBaYEugN9AZ6A4sGIgOLRiIjkZHISERxrSbFVajl"
        b"65EseAueIoAJzIqY/OAJPtAVPbj2pjXdyY/5AgIY1nTP4Z7D/Xaoenq74dW+rKn+BXVrqn8zryBWL9o7UB2NXlBQ239ADn3E"
        b"f6/7BiU="
    ),
    "ZU_SWITCH": (16,
        b"eNpjfPl/A4MAA9Ob/ycZXvxnFmXoY3jzHwBpHAnY"
    ),
    "ZU_TETRIS": (16,
        b"eNot0dtywjAMBFDJSambGyn8/wcyAZoLCdMnddfbGZiTtSTbk1i22nuzbJl82Yw/fiU1SuRs1tqNqdUi6cRgeLrZSEqtB1n8"
        b"J4wPahm0iBm/ECdn1BoxktIy6rwrWjrRkw+lDPwe7tjiETPG/UcsYZ6JkxXpSlzUZFPnFknpRF5afGlx19yuuSMy7ulvtHxb"
        b"mpDQdg9umHiJQsaZBdSWeNqT8JJpjV8rlMTTUeN5R6RdiSfMkd644BzVJ17BGlUGr6j4VRaxik2UmvkUVSNaO5HOJsMuPb4t"
        b"0qBxvvKD1GTEImoX8Ig/JvWe8g=="
    ),
    "ZU_UNFOLD": (16,
        b"eNpjYGVoZGZlYGBl6GBmYWD89b8ByANSLRAKJMgEEvz1HygApRohVAfzz/8AIhYUvw=="
    ),
}
