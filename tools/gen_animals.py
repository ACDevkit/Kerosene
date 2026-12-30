"""Animals for data/peds.txt: every animal model in the game's name list, by class and habitat, with English names.

Usage: python tools/gen_animals.py [animal model names, one per line; default tools/animal_models.txt] [--write]
The names come from the Vice Viewer VI name list (tools/bin/names.txt.gz): every `cr?_<species>_<variant>_<m|f>_<nn>`
model (cra amphibians, crb birds, crc crustaceans, crf fish, cri insects and spiders, crm mammals, crr reptiles). The
old a_c_* names (alligator, bat, crawfish, Canada goose, parrot, wild turkey) are gone: the game has no such models.
A numbered family with a gap (bald eagle _00 and _03) gets the missing numbers too: the plugin checks
every name against the running game and hides the ones it rejects.
Output lines: `Animals/<Class>/<Habitat>|<model>||name=<English>` (peds.txt), and with --write the Animals lines of
data/peds.txt and src/models_default.inc are replaced and Chinese names are added to data/locales/zh-CN.ini
(name.ped.<model>; xuanwoa's existing ones are kept).
"""
import os
import re
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")

# key (model name without its prefix and _<g>_<nn>) -> (English, Chinese, habitat override or "")
N = {
    # amphibians
    "frog_bullamerican": ("American Bullfrog", "美洲牛蛙", ""), "frog_bullcssmmghh": ("Bullfrog (Mission)", "牛蛙（任务）", ""),
    "frog_leopardsouthern": ("Southern Leopard Frog", "南方豹蛙", ""), "frog_pig": ("Pig Frog", "猪蛙", ""),
    "frog_treegreenamerican": ("Green Tree Frog", "绿树蛙", ""), "toad_cane": ("Cane Toad", "海蟾蜍", ""),
    "toad_southern": ("Southern Toad", "南部蟾蜍", ""),
    # birds
    "anhinga_anhinga": ("American Anhinga", "美洲蛇鸟", ""), "bird_prototype": ("Bird (Prototype)", "鸟（原型）", ""),
    "caracara_crestednorthern": ("Crested Caracara", "卡拉卡拉鹰", ""), "cardinal_northern": ("Northern Cardinal", "北方红雀", ""),
    "chickadee_carolina": ("Black-Capped Chickadee", "黑顶山雀", ""), "chicken_cubalaya": ("Cubalaya Chicken", "古巴鸡", "Land"),
    "chicken_leghorn": ("Leghorn Chicken", "来航鸡", "Land"), "cockatoo_crestedyellow": ("Yellow-Crested Cockatoo", "小葵花凤头鹦鹉", ""),
    "cormorant_doublecrested": ("Double-Crested Cormorant", "双冠鸬鹚", ""), "crane_whooping": ("Whooping Crane", "美洲鹤", ""),
    "crow_american": ("American Crow", "美洲乌鸦", ""), "dodo_generic": ("Dodo", "嘟嘟鸟", "Land"),
    "duck_mottled": ("Mottled Duck", "斑鸭", ""), "duck_mutated": ("Mutated Mottled Duck", "变异斑鸭", ""),
    "duck_pekinamerican": ("American Pekin Duck", "美系北京鸭", ""), "duck_rarecolored": ("Rare Colored Duck", "稀有花色鸭", ""),
    "eagle_bald": ("Bald Eagle", "白头雕", ""), "eagle_golden": ("Golden Eagle", "金雕", ""), "egret_great": ("Great Egret", "大白鹭", ""),
    "falcon_peregrineamerican": ("Peregrine Falcon", "游隼", ""), "finch_goldamerican": ("American Goldfinch", "北美金翅雀", ""),
    "finch_house": ("House Finch", "家朱雀", ""), "flamingo_american": ("American Flamingo", "美洲火烈鸟", ""),
    "frigatebird_magnificent": ("Magnificent Frigatebird", "华丽军舰鸟", ""), "gallinule_purpleamerican": ("Purple Gallinule", "紫水鸡", ""),
    "gannet_northern": ("Northern Gannet", "北方塘鹅", ""), "goose_canada": ("Canada Goose", "加拿大大雁", ""),
    "gull_herringamerican": ("Herring Gull", "银鸥", ""), "gull_laughing": ("Laughing Gull", "笑鸥", ""),
    "gull_mutated": ("Mutated American Herring Gull", "变异美洲银鸥", ""), "hawk_shoulderedred": ("Red-Shouldered Hawk", "红肩鹰", ""),
    "hawk_tailedredeastern": ("Red-Tailed Hawk", "红尾鹰", ""), "heron_bluegreat": ("Great Blue Heron", "大蓝鹭", ""),
    "heron_common": ("Heron", "苍鹭", ""), "heron_tricolored": ("Tricolored Heron", "三色鹭", ""), "ibis_glossy": ("Glossy Ibis", "彩鹮", ""),
    "ibis_whiteamerican": ("American White Ibis", "美洲白鹮", ""), "jay_blueflorida": ("Blue Jay", "蓝松鸦", ""),
    "jay_scrubflorida": ("Scrub Jay", "西丛鸦", ""), "killdeer_generic": ("Killdeer", "双领鸻", ""),
    "loon_common": ("Common Loon", "普通潜鸟", ""), "mockingbird_northern": ("Northern Mockingbird", "北方反舌鸟", ""),
    "oriole_baltimore": ("New World Oriole", "美洲黄鹂", ""), "oriole_breastedspot": ("Spot-Breasted Oriole", "斑胸拟鹂", ""),
    "oriole_orchard": ("Orchard Oriole", "圃拟鹂", ""), "osprey_western": ("Western Osprey", "西部鱼鹰", ""),
    "owl_barnamerican": ("American Barn Owl", "美洲仓鸮", ""), "owl_hornedgreateastern": ("Eastern Great Horned Owl", "东部大角鸮", ""),
    "parakeet_monk": ("Monk Parakeet", "和尚鹦鹉", ""), "parrot_amazonredcrowned": ("Red-Crowned Parrot", "红额鹦鹉", ""),
    "parrot_macawblueyellow": ("Blue-and-Yellow Macaw", "蓝黄金刚鹦鹉", ""), "parrot_macawscarlet": ("Scarlet Macaw", "五彩金刚鹦鹉", ""),
    "party_dove": ("Party Dove", "派对鸽", ""), "peafowl_indian": ("Indian Peacock", "印度孔雀", "Land"),
    "pelican_browneastern": ("Eastern Brown Pelican", "褐鹈鹕", ""), "pelican_mutated": ("Mutated Eastern Brown Pelican", "变异褐鹈鹕", ""),
    "pelican_whiteamerican": ("American White Pelican", "美洲白鹈鹕", ""), "pigeon_rock": ("Rock Pigeon", "岩鸽", ""),
    "robin_american": ("American Robin", "美洲知更鸟", ""), "sanderling_generic": ("Sanderling", "三趾鹬", ""),
    "sandpiper_spotted": ("Spotted Sandpiper", "斑腹矶鹬", ""), "sparrow_house": ("House Sparrow", "麻雀", ""),
    "spoonbill_roseate": ("Roseate Spoonbill", "玫瑰琵鹭", ""), "stork_wood": ("Wood Stork", "林鹳", ""),
    "swan_trumpeter": ("Trumpeter Swan", "黑嘴天鹅", ""), "tern_caspian": ("Caspian Tern", "红嘴巨鸥", ""),
    "turkey_wildflorida": ("Leonida Wild Turkey", "雷奥奈达野火鸡", "Land"), "vulture_black": ("Black Vulture", "黑秃鹫", ""),
    "vulture_turkey": ("Turkey Vulture", "红头美洲鹫", ""), "woodpecker_cockadedred": ("Red-Cockaded Woodpecker", "红冠啄木鸟", ""),
    "woodpecker_redbellied": ("Red-Bellied Woodpecker", "红腹啄木鸟", ""),
    # crustaceans (Misc)
    "crab_landblue": ("Blue Land Crab", "蓝色地蟹", "Land"), "crab_landcuban": ("Cuban Land Crab", "古巴地蟹", "Land"),
    "crab_secrearo": ("Crab (Secrearo)", "Secrearo 螃蟹", "Land"), "crab_stoneflorida": ("Leonida Stone Crab", "雷奥奈达石蟹", "Water"),
    "crawfish_louisiana": ("Louisiana Crawfish", "路易斯安那小龙虾", "Water"), "lobster_spinycaribbean": ("Caribbean Spiny Lobster", "加勒比刺龙虾", "Water"),
    # fish
    "barracuda_great": ("Great Barracuda", "大梭子鱼", ""), "bass_largemouth": ("Largemouth Bass", "大口黑鲈", ""),
    "bass_searock": ("Rock Sea Bass", "岩海鲈", ""), "bass_striped": ("Striped Bass", "条纹鲈", ""), "bluegill_generic": ("Bluegill", "蓝鳃太阳鱼", ""),
    "carp_koi": ("Koi", "锦鲤", ""), "catfish_channel": ("Channel Catfish", "美洲河鲶", ""), "chart_shark_tiger": ("Tiger Shark (Chart)", "虎鲨（海图）", ""),
    "chubsucker_lake": ("Lake Chubsucker", "湖吸口鱼", ""), "cobia_generic": ("Cobia", "军曹鱼", ""),
    "damselfish_yellowtail": ("Yellowtail Damselfish", "黄尾雀鲷", ""), "dolphinfish_common": ("Mahi-Mahi", "鬼头刀", ""),
    "drum_black": ("Black Drum", "黑鼓鱼", ""), "eel_american": ("American Eel", "美洲鳗", ""), "eel_moraygreen": ("Green Moray Eel", "绿海鳗", ""),
    "eel_morayspotted": ("Spotted Moray Eel", "斑海鳗", ""), "fish_salt": ("Salt Fish", "盐鱼", ""), "fish_sugar": ("Candy Fish", "糖果鱼", ""),
    "frankenfish_standard": ("Frankenfish", "弗兰肯鱼", ""), "gar_florida": ("Leonida Gar", "雷奥奈达雀鳝", ""), "grouper_black": ("Black Grouper", "黑石斑鱼", ""),
    "grouper_goliathatlantic": ("Atlantic Goliath Grouper", "大西洋巨石斑鱼", ""), "grouper_tiger": ("Tiger Grouper", "老虎斑", ""),
    "grunt_bluestriped": ("Bluestriped Grunt", "蓝仿石鲈", ""), "herring_threadatlantic": ("Atlantic Thread Herring", "大西洋后丝鲱", ""),
    "hogfish_generic": ("Hogfish", "猪隆头鱼", ""), "jack_ambergreater": ("Greater Amberjack", "大琥珀鱼", ""),
    "lionfish_red": ("Red Lionfish", "红狮子鱼", ""), "mackerel_spanishatlantic": ("Atlantic Spanish Mackerel", "大西洋马鲛鱼", ""),
    "parrotfish_stoplight": ("Stoplight Parrotfish", "绿鹦鲷", ""), "permit_generic": ("Permit", "鲳鱼", ""),
    "pickeral_redfin": ("Redfin Pickerel", "红鳍狗鱼", ""), "porgy_littlehead": ("Littlehead Porgy", "小头芦鲷", ""),
    "sailfish_atlantic": ("Atlantic Sailfish", "大西洋旗鱼", ""), "shark_blacktip": ("Blacktip Shark", "黑边鳍真鲨", ""),
    "shark_bull": ("Bull Shark", "公牛鲨", ""), "shark_hammerheadgreat": ("Great Hammerhead Shark", "大锤头鲨", ""),
    "shark_nurse": ("Nurse Shark", "铰口鲨", ""), "shark_tiger": ("Tiger Shark", "虎鲨", ""), "snapper_rednorthern": ("Northern Red Snapper", "北方红鲷鱼", ""),
    "snapper_yellowtail": ("Yellowtail Snapper", "黄尾笛鲷", ""), "snook_common": ("Common Snook", "锯盖鱼", ""),
    "spadefish_atlantic": ("Atlantic Spadefish", "大西洋棘白鲳", ""), "stingray_atlantic": ("Atlantic Stingray", "大西洋黄貂鱼", ""),
    "sunfish_redbreast": ("Redbreast Sunfish", "红胸太阳鱼", ""), "swordfish_atlanticnorth": ("North Atlantic Swordfish", "北大西洋剑鱼", ""),
    "tarpon_atlantic": ("Atlantic Tarpon", "大西洋大海鲢", ""), "tuna_bluefinatlantic": ("Atlantic Bluefin Tuna", "大西洋蓝鳍金枪鱼", ""),
    "tuna_yellowfin": ("Yellowfin Tuna", "黄鳍金枪鱼", ""), "ray_eaglesouthern": ("Southern Eagle Ray", "南方鹞鲼", ""),
    "ray_eaglespotted": ("Spotted Eagle Ray", "斑点鹞鲼", ""), "ray_mantaoceanicgiant": ("Giant Oceanic Manta Ray", "巨型大洋魔鬼鱼", ""),
    "mermaid_formaldehyde": ("Mermaid (Formaldehyde)", "美人鱼（福尔马林）", ""),
    # jellyfish (Misc, water)
    "jellyfish_manowar": ("Portuguese Man O' War", "僧帽水母", "Water"), "jellyfish_moon": ("Moon Jellyfish", "海月水母", "Water"),
    # insects and spiders (Misc)
    "chase_tarantula_redknee": ("Red-Knee Tarantula (Chase)", "红膝狼蛛（追逐）", "Land"), "fly_blow": ("Blow Fly", "丽蝇", "Sky"),
    # mammals
    "armadillo_ninebanded": ("Nine-Banded Armadillo", "九带犰狳", ""), "bat_brownbig": ("Big Brown Bat", "大褐蝠", "Sky"),
    "bear_blackamerican": ("American Black Bear", "美洲黑熊", ""), "bear_legendary": ("Unique Black Bear", "独特黑熊", ""),
    "bear_polar": ("Polar Bear", "北极熊", ""), "boar_legendary": ("Unique Wild Boar", "独特野猪", ""), "boar_rarespotted": ("Spotted Wild Boar", "斑点野猪", ""),
    "boar_wild": ("Wild Boar", "野猪", ""), "bobcat_florida": ("Leonida Bobcat", "雷奥奈达山猫", ""), "bobcat_rareblack": ("Leonida Black Bobcat", "雷奥奈达黑山猫", ""),
    "cat_domestic": ("Domestic Cat", "家猫", ""), "cat_feral": ("Gomez", "戈麦斯", ""), "cat_shorthairamerican": ("American Shorthair", "美国短毛猫", ""),
    "cattle_holstein": ("Holstein Cattle", "荷斯坦牛", ""), "cattle_runaway": ("Runaway Cow", "逃跑的牛", ""),
    "cattle_ufoabduction": ("Cow (UFO Abduction)", "牛（UFO 绑架）", ""), "chimpanzee": ("Chimpanzee", "黑猩猩", ""),
    "chimpanzee_western": ("Chimpanzee", "黑猩猩", ""), "coyote": ("Northern Coyote", "北方郊狼", ""), "coyote_legendary": ("Unique Coyote", "独特郊狼", ""),
    "deer_agh": ("Deer (AGH)", "鹿（AGH）", ""), "deer_aghlegendary": ("Legendary Deer (AGH)", "传奇鹿（AGH）", ""),
    "deer_legendary": ("Unique Buck", "独特公鹿", ""), "deer_rarepileated": ("Rare Pileated Deer", "稀有冠鹿", ""),
    "deer_whitetailed": ("Whitetail Deer", "白尾鹿", ""),
    "dog_boxer": ("Boxer", "拳师犬", ""), "dog_boxerstray": ("Boxer, Stray", "流浪拳师犬", ""),
    "dog_bulldogfrench": ("French Bulldog", "法国斗牛犬", ""), "dog_bulldogfrenchstray": ("French Bulldog, Stray", "流浪法国斗牛犬", ""),
    "dog_carolina": ("Gloriana Dog", "葛洛丽亚纳犬", ""), "dog_carolinastray": ("Gloriana Dog, Stray", "流浪葛洛丽亚纳犬", ""),
    "dog_catahoulacur": ("Catahoula Cur", "卡他豪拉豹犬", ""), "dog_catahoulacurstray": ("Catahoula Cur, Stray", "流浪卡他豪拉豹犬", ""),
    "dog_chihuahua": ("Chihuahua", "吉娃娃", ""), "dog_chihuahuastray": ("Chihuahua, Stray", "流浪吉娃娃", ""),
    "dog_collieborder": ("Border Collie", "边境牧羊犬", ""), "dog_collieborderstray": ("Border Collie, Stray", "流浪边境牧羊犬", ""),
    "dog_dachshund": ("Dachshund", "腊肠犬", ""), "dog_foxhoundamerican": ("American Foxhound", "美洲猎狐犬", ""),
    "dog_foxhoundamericanstray": ("American Foxhound, Stray", "流浪美洲猎狐犬", ""), "dog_malinoisbelgian": ("Belgian Malinois", "比利时马犬", ""),
    "dog_maltese": ("Maltese Dog", "马尔济斯犬", ""), "dog_pinscherdoberman": ("Doberman Pinscher", "杜宾犬", ""),
    "dog_poodlestandard": ("Standard Poodle", "标准型贵宾犬", ""), "dog_retrieverlabrador": ("Labrador Retriever", "拉布拉多寻回犬", ""),
    "dog_retrieverlabradorstray": ("Labrador Retriever, Stray", "流浪拉布拉多寻回犬", ""), "dog_rottweiler": ("Rottweiler", "罗威纳犬", ""),
    "dog_rottweilerstray": ("Rottweiler, Stray", "流浪罗威纳犬", ""), "dog_shepherdaustralian": ("Australian Shepherd", "澳洲牧羊犬", ""),
    "dog_shepherdgerman": ("German Shepherd", "德国牧羊犬", ""), "dog_shepherdgermanstray": ("German Shepherd, Stray", "流浪德国牧羊犬", ""),
    "dog_terrierbullpitamerican": ("American Pit Bull Terrier", "比特犬", ""),
    "dog_terrierbullpitamericanstray": ("American Pit Bull Terrier, Stray", "流浪比特犬", ""),
    "dog_terrieryorkshire": ("Yorkshire Terrier", "约克夏犬", ""), "dog_terrieryorkshirestray": ("Yorkshire Terrier, Stray", "流浪约克夏犬", ""),
    "dolphin_bottlenosecommon": ("Bottlenose Dolphin", "宽吻海豚", "Water"), "dolphin_shortbeakedcommon": ("Short-Beaked Common Dolphin", "短吻真海豚", "Water"),
    "fox_gray": ("Gray Fox", "灰狐", ""), "fox_legendary": ("Unique White Fox", "独特白狐", ""), "fox_rareblack": ("Black Fox", "黑狐", ""),
    "fox_raregolden": ("Golden Fox", "金狐", ""), "fox_redamerican": ("American Red Fox", "美洲赤狐", ""),
    "goat_alpine": ("Alpine Goat", "阿尔卑斯山羊", ""), "goat_dtchdt": ("Goat (Mission)", "山羊（任务）", ""), "horse": ("Horse", "马", ""),
    "horse_generic": ("American Quarter Horse", "美国夸特马", ""), "horse_quarter": ("Quarter Horse", "夸特马", ""), "macaque_rhesus": ("Rhesus Macaque", "恒河猴", ""),
    "manatee_florida": ("Leonida Manatee", "雷奥奈达海牛", "Water"), "manatee_formaldehyde": ("Manatee (Formaldehyde)", "海牛（福尔马林）", "Water"),
    "monkey_capuchinwhiteheaded": ("White-Headed Capuchin", "白头卷尾猴", ""), "mouse_house": ("House Mouse", "家鼠", ""),
    "muskrat_roundtailed": ("Round-Tailed Muskrat", "圆尾麝鼠", ""), "nutria": ("Nutria", "海狸鼠", ""), "opossum_virginia": ("Gloriana Opossum", "葛洛丽亚纳负鼠", ""),
    "otter_riveramericannorth": ("North American River Otter", "北美河獭", "Water"), "panther_black": ("Leonida Black Panther", "雷奥奈达黑山狮", ""),
    "panther_florida": ("Leonida Panther", "雷奥奈达山狮", ""), "panther_legendary": ("Unique Panther", "独特山狮", ""),
    "panther_rareblacksouthern": ("Rare Southern Black Panther", "稀有南方黑豹", ""), "pig_yorkshireamerican": ("American Yorkshire Pig", "美国约克夏猪", ""),
    "rabbit_cottontaileastern": ("Eastern Cottontail Rabbit", "东部棉尾兔", ""), "rabbit_marsh": ("Marsh Rabbit", "沼泽兔", ""),
    "raccoon_northern": ("Northern Raccoon", "北方浣熊", ""), "rat_brown": ("Brown Rat", "棕鼠", ""), "sheep_coastgulf": ("Gulf Coast Sheep", "海湾绵羊", ""),
    "skunk_spottedeastern": ("Eastern Spotted Skunk", "东部斑臭鼬", ""), "squirrel_grayeastern": ("Eastern Gray Squirrel", "东部灰松鼠", ""),
    "tiger_bengal": ("Bengal Tiger", "孟加拉虎", ""), "whale_humpback": ("Humpback Whale", "座头鲸", "Water"), "whale_orca": ("Orca", "虎鲸", "Water"),
    "whale_sperm": ("Sperm Whale", "抹香鲸", "Water"),
    # reptiles
    "alligator_american": ("American Alligator", "美国短吻鳄", "Water"), "alligator_legendary": ("Unique Swamp Alligator", "独特沼泽短吻鳄", "Water"),
    "alligator_twohead": ("Two-Headed Alligator", "双头短吻鳄", "Water"), "caiman_spectacled": ("Spectacled Caiman", "眼镜凯门鳄", "Water"),
    "crocodile_american": ("American Crocodile", "美洲鳄", "Water"), "crocodile_legendary": ("Unique Crocodile", "独特鳄鱼", "Water"),
    "crocodile_mutated": ("Mutated American Crocodile", "变异美洲鳄", "Water"), "iguana_green": ("Green Iguana", "绿鬣蜥", ""),
    "iguana_rareblue": ("Blue Axanthic Iguana", "蓝岩鬣蜥", ""), "iguana_rarered": ("Super Red Iguana", "超级红鬣蜥", ""), "monitor_nile": ("Nile Monitor", "尼罗河巨蜥", ""),
    "snake_coraleastern": ("Eastern Coral Snake", "东部珊瑚蛇", ""), "snake_corn": ("Corn Snake", "玉米蛇", ""),
    "snake_cottonmouthflorida": ("Florida Cottonmouth", "佛罗里达食鱼蝮", ""), "snake_kingflorida": ("Leonida Kingsnake", "雷奥奈达王蛇", ""),
    "snake_pythonburmese": ("Burmese Python", "缅甸蟒蛇", ""), "snake_pythoninfluencer": ("Burmese Python (Influencer)", "缅甸蟒（网红）", ""),
    "snake_rattlediamondbackeastern": ("Eastern Diamondback Rattlesnake", "东部菱斑响尾蛇", ""), "tortoise_bedazzled": ("Bedazzled Tortoise", "镶钻陆龟", ""),
    "tortoise_gopher": ("Gopher Tortoise", "地鼠穴龟", ""), "turtle_boxflorida": ("Box Turtle", "箱龟", ""),
    "turtle_seagreen": ("Green Sea Turtle", "绿海龟", "Water"), "turtle_snappingflorida": ("Snapping Turtle", "鳄龟", "Water"),
    "turtle_softshellflorida": ("Softshell Turtle", "软壳龟", "Water"),
}
CLASS = {"cra": ("Amphibians", "Land"), "crb": ("Birds", "Sky"), "crc": ("Crustaceans & Insects", "Water"), "crf": ("Fish", "Water"),
         "cri": ("Crustaceans & Insects", "Land"), "crm": ("Mammals", "Land"), "crr": ("Reptiles", "Land")}
MISC_KEYS = {"jellyfish_manowar", "jellyfish_moon"}  # not fish: with the crustaceans and insects
PAT = re.compile(r"^(cr[a-z])_([a-z0-9_]+)_([mf])_([0-9]{2})$")


def rows(names):
    names = set(names)
    # fill numbered gaps in a family (only up to the highest number seen)
    fam = {}
    for n in names:
        m = PAT.match(n)
        if m:
            fam.setdefault((m.group(1), m.group(2), m.group(3)), set()).add(int(m.group(4)))
    for (pre, key, g), nums in fam.items():
        for i in range(max(nums) + 1):
            names.add(f"{pre}_{key}_{g}_{i:02d}")
    out = []
    for n in sorted(names):
        m = PAT.match(n)
        if not m:
            continue
        pre, key, g, nn = m.group(1), m.group(2), m.group(3), int(m.group(4))
        if key not in N:
            print("no name for", n, file=sys.stderr)
            continue
        en, zh, hab = N[key]
        cls, defhab = CLASS[pre]
        if key in MISC_KEYS:
            cls = "Crustaceans & Insects"
        hab = hab or defhab
        both = (pre, key, "m") in fam and (pre, key, "f") in fam
        if both or g == "f":
            en += " (Female)" if g == "f" else " (Male)"
            zh += "（雌）" if g == "f" else "（雄）"
        if nn > 0 or len(fam.get((pre, key, g), ())) > 1:
            en += f" {nn + 1}"
            zh += f" {nn + 1}"
        out.append((cls, hab, n, en, zh))
    return out


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    src = args[0] if args else os.path.join(ROOT, "tools", "animal_models.txt")
    names = [l.strip() for l in open(src, encoding="utf-8") if l.strip()]
    r = rows(names)
    lines = [f"Animals/{cls}/{hab}|{n}||name={en}" for cls, hab, n, en, zh in r]
    if "--write" not in sys.argv:
        print("\n".join(lines))
        return
    p = os.path.join(ROOT, "data", "peds.txt")
    raw = open(p, encoding="utf-8", newline="").read()
    nl = "\r\n" if "\r\n" in raw else "\n"
    keep = [l for l in raw.replace("\r\n", "\n").split("\n") if not l.startswith("Animals")]
    while keep and not keep[-1]:
        keep.pop()
    at = max(i for i, l in enumerate(keep) if "|" in l) + 1
    keep[at:at] = lines
    open(p, "w", encoding="utf-8", newline="").write(nl.join(keep) + nl)
    # the embedded fallback list
    p = os.path.join(ROOT, "src", "models_default.inc")
    src = open(p, encoding="utf-8", newline="").read()
    nl2 = "\r\n" if "\r\n" in src else "\n"
    s = src.replace("\r\n", "\n")
    a = s.index("static const char* const kDefaultPeds[] = {")
    b = s.index("};", a)
    body = s[a:b]
    entries = [e for e in re.findall(r'"((?:[^"\\]|\\.)*)"', body) if not e.startswith("Animals")]
    entries += lines
    chunks, cur = [], "   "
    for e in entries:
        item = ' "' + e.replace('\\', '\\\\').replace('"', '\\"') + '",'
        if len(cur) + len(item) > 118:
            chunks.append(cur)
            cur = "   "
        cur += item
    chunks.append(cur)
    s = s[:a] + "static const char* const kDefaultPeds[] = {\n" + "\n".join(chunks) + "\n" + s[b:]
    open(p, "w", encoding="utf-8", newline="").write(s.replace("\n", nl2))
    # Chinese names (keep the ones already there)
    p = os.path.join(ROOT, "data", "locales", "zh-CN.ini")
    zraw = open(p, encoding="utf-8", newline="").read()
    znl = "\r\n" if "\r\n" in zraw else "\n"
    have = set(re.findall(r"^name\.ped\.([^=]+)=", zraw, re.M))
    add = [f"name.ped.{n}={zh}" for cls, hab, n, en, zh in r if n not in have]
    if add:
        if not zraw.endswith(znl):
            zraw += znl
        zraw += znl.join(add) + znl
        open(p, "w", encoding="utf-8", newline="").write(zraw)
    from collections import Counter
    print(len(r), "animals;", dict(Counter(c for c, *_ in r)), dict(Counter(h for _, h, *_ in r)), len(add), "Chinese names added")


if __name__ == "__main__":
    main()
